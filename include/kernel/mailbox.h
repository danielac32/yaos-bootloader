#ifndef __KERNEL_MAILBOX_H__
#define __KERNEL_MAILBOX_H__

#include <types.h>
#include <kernel/lock.h>

#define NMAILBOX		16

#define MAILBOX_FREE		0
#define MAILBOX_ALLOC		1

struct mbox {
	struct semaphore sender;	/* free slots */
	struct semaphore receiver;	/* queued messages */
	unsigned int max;
	unsigned int count;
	unsigned int start;
	unsigned char state;
	int *msgs;
};

typedef unsigned int mailbox;

void mailboxInit(void);
mailbox mailboxAlloc(unsigned int max);
int mailboxSend(mailbox box, int msg);
int mailboxReceive(mailbox box);
int mailboxCount(mailbox box);
int mailboxFree(mailbox box);

#endif /* __KERNEL_MAILBOX_H__ */
