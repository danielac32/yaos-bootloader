/*
 * Integer mailboxes on YaOS primitives.
 *
 * Structured after Xinu's mailbox, but the per-box thread synchronisation is
 * a pair of YaOS semaphores (free slots / queued messages) and the ring
 * indices are protected with local IRQ masking.  No Xinu wait/signal or
 * spinlock emulation is used.
 */

#include <kernel/mailbox.h>
#include <kernel/page.h>
#include <kernel/interrupt.h>
#include <kernel/sched.h>
#include <error.h>
#include <string.h>

static struct mbox mboxtab[NMAILBOX];

void mailboxInit(void)
{
	int i;

	for (i = 0; i < NMAILBOX; i++) {
		mboxtab[i].state = MAILBOX_FREE;
		mboxtab[i].max = 0;
		mboxtab[i].count = 0;
		mboxtab[i].start = 0;
		mboxtab[i].msgs = NULL;
		sem_init(&mboxtab[i].sender, 0);
		sem_init(&mboxtab[i].receiver, 0);
	}
}

mailbox mailboxAlloc(unsigned int max)
{
	unsigned int flags;
	mailbox box = NMAILBOX;
	int i;

	if (max == 0)
		return NMAILBOX;

	irq_save(flags);
	for (i = 0; i < NMAILBOX; i++) {
		if (mboxtab[i].state != MAILBOX_FREE)
			continue;

		mboxtab[i].msgs = kmalloc(max * sizeof(int));
		if (!mboxtab[i].msgs)
			break;

		mboxtab[i].max = max;
		mboxtab[i].count = 0;
		mboxtab[i].start = 0;
		mboxtab[i].state = MAILBOX_ALLOC;
		sem_init(&mboxtab[i].sender, max);
		sem_init(&mboxtab[i].receiver, 0);
		box = i;
		break;
	}
	irq_restore(flags);

	return box;
}

int mailboxSend(mailbox box, int msg)
{
	struct mbox *m;
	unsigned int flags;

	if (box >= NMAILBOX)
		return -EINVAL;

	m = &mboxtab[box];

	if (sem_wait(&m->sender, INF) < 0)
		return -ETIME;

	irq_save(flags);
	if (m->state != MAILBOX_ALLOC) {
		irq_restore(flags);
		sem_inc(&m->sender);
		return -EINVAL;
	}

	m->msgs[(m->start + m->count) % m->max] = msg;
	m->count++;
	irq_restore(flags);

	sem_inc(&m->receiver);
	return 0;
}

int mailboxReceive(mailbox box)
{
	struct mbox *m;
	unsigned int flags;
	int msg;

	if (box >= NMAILBOX)
		return -EINVAL;

	m = &mboxtab[box];

	if (sem_wait(&m->receiver, INF) < 0)
		return -ETIME;

	irq_save(flags);
	if (m->state != MAILBOX_ALLOC) {
		irq_restore(flags);
		sem_inc(&m->receiver);
		return -EINVAL;
	}

	msg = m->msgs[m->start];
	m->start = (m->start + 1) % m->max;
	m->count--;
	irq_restore(flags);

	sem_inc(&m->sender);
	return msg;
}

int mailboxCount(mailbox box)
{
	unsigned int flags;
	int count;

	if (box >= NMAILBOX)
		return -EINVAL;

	irq_save(flags);
	count = mboxtab[box].state == MAILBOX_ALLOC ? (int)mboxtab[box].count : -EINVAL;
	irq_restore(flags);

	return count;
}

int mailboxFree(mailbox box)
{
	struct mbox *m;
	unsigned int flags;

	if (box >= NMAILBOX)
		return -EINVAL;

	m = &mboxtab[box];

	irq_save(flags);
	if (m->state != MAILBOX_ALLOC) {
		irq_restore(flags);
		return -EINVAL;
	}
	m->state = MAILBOX_FREE;
	irq_restore(flags);

	/* Release every blocked sender/receiver so they observe the free box. */
	wq_wake(&m->sender.wq, WQ_ALL);
	wq_wake(&m->receiver.wq, WQ_ALL);

	kfree(m->msgs);
	m->msgs = NULL;
	m->max = m->count = m->start = 0;
	return 0;
}
