/*
 * Kernel monitor: reentrant owner+depth lock.
 *
 * Structured after Xinu's monitor (lock/unlock/moncreate/monfree/moncount):
 * same owner may lock recursively; unlock validates owner and count; the last
 * unlock hands the monitor to one waiter. Implemented on YaOS primitives:
 * irq_save/irq_restore, current task pointer, and waitqueue.
 */

#include <kernel/monitor.h>
#include <kernel/init.h>
#include <kernel/waitqueue.h>
#include <kernel/lock.h>
#include <kernel/task.h>
#include <kernel/sched.h>
#include <error.h>

struct monent mon_table[MON_NMON];

void moninit(void)
{
	unsigned int i;

	for (i = 0; i < MON_NMON; i++) {
		mon_table[i].state = MON_MFREE;
		mon_table[i].owner = MON_NOOWNER;
		mon_table[i].count = 0;
		mon_table[i].wq = (struct waitqueue_head)INIT_WAIT_HEAD(mon_table[i].wq);
	}
}

monitor moncreate(void)
{
	unsigned int i;
	unsigned int flags;

	for (i = 0; i < MON_NMON; i++) {
		irq_save(flags);
		if (MON_MFREE == mon_table[i].state) {
			mon_table[i].state = MON_MUSED;
			mon_table[i].owner = MON_NOOWNER;
			mon_table[i].count = 0;
			mon_table[i].wq = (struct waitqueue_head)INIT_WAIT_HEAD(mon_table[i].wq);
			irq_restore(flags);
			return (monitor)i;
		}
		irq_restore(flags);
	}

	return (monitor)MON_NMON;
}

void monfree(monitor m)
{
	struct monent *mp;
	unsigned int flags;

	if (MON_ISBAD(m))
		return;

	irq_save(flags);
	mp = &mon_table[m];
	if (MON_MFREE == mp->state) {
		irq_restore(flags);
		return;
	}
	mp->state = MON_MFREE;
	mp->owner = MON_NOOWNER;
	mp->count = 0;
	irq_restore(flags);

	/* wake any stale waiters so they can observe MFREE */
	wq_wake(&mp->wq, WQ_ALL);
}

unsigned int moncount(monitor m)
{
	unsigned int flags;
	unsigned int count;

	if (MON_ISBAD(m))
		return 0;

	irq_save(flags);
	if (MON_MFREE == mon_table[m].state)
		count = 0;
	else
		count = mon_table[m].count;
	irq_restore(flags);

	return count;
}

int monlock(monitor m)
{
	struct monent *mp;
	unsigned int flags;

	if (MON_ISBAD(m))
		return -EINVAL;

	mp = &mon_table[m];

	irq_save(flags);
	if (MON_MUSED != mp->state) {
		irq_restore(flags);
		return -EINVAL;
	}
	/* owner re-entering: only deepen the count */
	if (mp->owner == current) {
		mp->count++;
		irq_restore(flags);
		return 0;
	}
	irq_restore(flags);

	for (;;) {
		irq_save(flags);
		if (MON_MUSED != mp->state) {
			irq_restore(flags);
			return -EINVAL;
		}
		if (mp->owner == MON_NOOWNER) {
			mp->owner = current;
			mp->count = 1;
			irq_restore(flags);
			return 0;
		}
		irq_restore(flags);

		/* wait for the owner to release; waiter will retry */
		sleep_in_waitqueue(&mp->wq, INF);
	}
}

int monunlock(monitor m)
{
	struct monent *mp;
	unsigned int flags;
	int wake = 0;

	if (MON_ISBAD(m))
		return -EINVAL;

	mp = &mon_table[m];

	irq_save(flags);
	if (MON_MUSED != mp->state || 0 == mp->count || mp->owner != current) {
		irq_restore(flags);
		return -EPERM;
	}

	if (--mp->count == 0) {
		mp->owner = MON_NOOWNER;
		wake = 1;
	}
	irq_restore(flags);

	if (wake)
		wq_wake(&mp->wq, 1);

	return 0;
}

static void __init mon_init(void)
{
	moninit();
}
REGISTER_INIT(mon_init, 0);
