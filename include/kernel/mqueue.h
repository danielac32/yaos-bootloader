#ifndef __KERNEL_MQUEUE_H__
#define __KERNEL_MQUEUE_H__

#include <types.h>
#include <kernel/lock.h>

#define MQ_MAXSLOTS		16
#define MQ_MAXMSG		256
#define MQ_FREE			0
#define MQ_USED			1
#define MQ_SLOTS		8

typedef unsigned int mqueue;

void mqueueInit(void);
mqueue mqcreate(unsigned int nslots, unsigned int maxmsg);
int mqsend(mqueue q, const void *buf, unsigned int len);
int mqreceive(mqueue q, void *buf, unsigned int cap);
int mqtryreceive(mqueue q, void *buf, unsigned int cap);
int mqfree(mqueue q);
int mqcount(mqueue q);

#endif /* __KERNEL_MQUEUE_H__ */
