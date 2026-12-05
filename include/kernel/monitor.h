#ifndef __MONITOR_H__
#define __MONITOR_H__

#include <types.h>
#include <kernel/task.h>
#include <kernel/waitqueue.h>

#define MON_NMON		8
#define MON_MFREE		0x01		/* this monitor is free        */
#define MON_MUSED		0x02		/* this monitor is used        */
#define MON_NOOWNER		((struct task *)0)	/* no task owns this monitor  */

typedef unsigned int monitor;

struct monent {
	char state;		/* MON_MFREE or MON_MUSED                     */
	struct task *owner;	/* task that owns the lock, or MON_NOOWNER  */
	unsigned int count;	/* number of lock actions performed          */
	struct waitqueue_head wq;	/* wait queue for the owning task          */
};

extern struct monent mon_table[MON_NMON];

/* Determine if a monitor is invalid or not in use  */
#define MON_ISBAD(m)		(((m) >= MON_NMON) || (MON_MFREE == mon_table[(m)].state))

/* Monitor function prototypes */
monitor moncreate(void);
void monfree(monitor m);
unsigned int moncount(monitor m);
int monlock(monitor m);
int monunlock(monitor m);
void moninit(void);

#endif				/* __MONITOR_H__ */
