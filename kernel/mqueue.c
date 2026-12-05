/*
 * Variable-size message queues on YaOS primitives.
 *
 * Each queue is a ring of fixed-size slots in PSRAM (kmalloc).  A message is
 * [uint16 length][payload], copied in and out.  Two YaOS semaphores provide
 * the blocking (free slots / available messages); the ring indices are
 * protected with local IRQ masking.
 */

#include <kernel/mqueue.h>
#include <kernel/page.h>
#include <kernel/interrupt.h>
#include <kernel/sched.h>
#include <error.h>
#include <string.h>

#define MQ_HDR	2	/* uint16 length prefix per slot */

struct mqent {
	unsigned char state;
	unsigned short nslots;
	unsigned short maxmsg;
	unsigned short slot_size;
	unsigned short head;
	unsigned short tail;
	unsigned short count;
	unsigned char *slots;
	struct semaphore free_slots;
	struct semaphore items;
};

static struct mqent mqtab[MQ_SLOTS];

void mqueueInit(void)
{
	int i;

	for (i = 0; i < MQ_SLOTS; i++) {
		mqtab[i].state = MQ_FREE;
		mqtab[i].slots = NULL;
		mqtab[i].nslots = 0;
		mqtab[i].maxmsg = 0;
		mqtab[i].count = 0;
		sem_init(&mqtab[i].free_slots, 0);
		sem_init(&mqtab[i].items, 0);
	}
}

mqueue mqcreate(unsigned int nslots, unsigned int maxmsg)
{
	unsigned int flags;
	mqueue q = MQ_SLOTS;
	int i;

	if (nslots == 0 || nslots > MQ_MAXSLOTS)
		nslots = MQ_MAXSLOTS;
	if (maxmsg == 0 || maxmsg > MQ_MAXMSG)
		maxmsg = MQ_MAXMSG;

	irq_save(flags);
	for (i = 0; i < MQ_SLOTS; i++) {
		struct mqent *m = &mqtab[i];
		unsigned int slot_size;

		if (m->state != MQ_FREE)
			continue;

		slot_size = (MQ_HDR + maxmsg + 3) & ~3U;
		m->slots = kmalloc(nslots * slot_size);
		if (!m->slots)
			break;

		m->nslots = nslots;
		m->maxmsg = maxmsg;
		m->slot_size = slot_size;
		m->head = m->tail = m->count = 0;
		m->state = MQ_USED;
		sem_init(&m->free_slots, nslots);
		sem_init(&m->items, 0);
		q = i;
		break;
	}
	irq_restore(flags);

	return q;
}

int mqsend(mqueue q, const void *buf, unsigned int len)
{
	struct mqent *m;
	unsigned int flags;
	unsigned char *slot;

	if (q >= MQ_SLOTS || !buf)
		return -EINVAL;

	m = &mqtab[q];
	if (m->state != MQ_USED)
		return -EINVAL;
	if (len > m->maxmsg)
		return -EMSGSIZE;

	if (sem_wait(&m->free_slots, INF) < 0)
		return -ETIME;

	irq_save(flags);
	if (m->state != MQ_USED) {
		irq_restore(flags);
		sem_inc(&m->free_slots);
		return -EINVAL;
	}

	slot = m->slots + (unsigned int)m->tail * m->slot_size;
	slot[0] = (unsigned char)(len & 0xff);
	slot[1] = (unsigned char)(len >> 8);
	memcpy(slot + MQ_HDR, buf, len);
	m->tail = (m->tail + 1) % m->nslots;
	m->count++;
	irq_restore(flags);

	sem_inc(&m->items);
	return (int)len;
}

static int mq_pop(mqueue q, void *buf, unsigned int cap, int block)
{
	struct mqent *m;
	unsigned int flags;
	unsigned char *slot;
	unsigned int len;

	if (q >= MQ_SLOTS || !buf)
		return -EINVAL;

	m = &mqtab[q];
	if (m->state != MQ_USED)
		return -EINVAL;

	if (block) {
		if (sem_wait(&m->items, INF) < 0)
			return -ETIME;
	} else {
		if (sem_wait(&m->items, 0) < 0)
			return -EAGAIN;
	}

	irq_save(flags);
	if (m->state != MQ_USED) {
		irq_restore(flags);
		sem_inc(&m->items);
		return -EINVAL;
	}

	slot = m->slots + (unsigned int)m->head * m->slot_size;
	len = (unsigned int)slot[0] | ((unsigned int)slot[1] << 8);
	if (len > cap)
		len = cap;
	memcpy(buf, slot + MQ_HDR, len);
	m->head = (m->head + 1) % m->nslots;
	m->count--;
	irq_restore(flags);

	sem_inc(&m->free_slots);
	return (int)len;
}

int mqreceive(mqueue q, void *buf, unsigned int cap)
{
	return mq_pop(q, buf, cap, 1);
}

int mqtryreceive(mqueue q, void *buf, unsigned int cap)
{
	return mq_pop(q, buf, cap, 0);
}

int mqcount(mqueue q)
{
	unsigned int flags;
	int count;

	if (q >= MQ_SLOTS)
		return -EINVAL;

	irq_save(flags);
	count = mqtab[q].state == MQ_USED ? (int)mqtab[q].count : -EINVAL;
	irq_restore(flags);

	return count;
}

int mqfree(mqueue q)
{
	struct mqent *m;
	unsigned int flags;

	if (q >= MQ_SLOTS)
		return -EINVAL;

	m = &mqtab[q];

	irq_save(flags);
	if (m->state != MQ_USED) {
		irq_restore(flags);
		return -EINVAL;
	}
	m->state = MQ_FREE;
	irq_restore(flags);

	wq_wake(&m->free_slots.wq, WQ_ALL);
	wq_wake(&m->items.wq, WQ_ALL);

	kfree(m->slots);
	m->slots = NULL;
	m->nslots = m->maxmsg = m->slot_size = 0;
	m->head = m->tail = m->count = 0;
	return 0;
}
