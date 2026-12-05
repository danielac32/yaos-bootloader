#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <kernel/mailbox.h>
#include <kernel/mqueue.h>

static int cmd_mbox(int argc, char **argv)
{
	mailbox box;
	int i;

	if (argc != 1)
		return -1;

	box = mailboxAlloc(4);
	if (box >= NMAILBOX) {
		printf("mailbox: alloc failed\n");
		return 0;
	}

	for (i = 0; i < 4; i++) {
		if (mailboxSend(box, i * 10) < 0)
			printf("mailbox: send %d failed\n", i);
	}

	printf("mailbox: count=%d\n", mailboxCount(box));
	for (i = 0; i < 4; i++) {
		int v = mailboxReceive(box);
		printf("mailbox: recv[%d]=%d\n", i, v);
	}

	mailboxFree(box);
	printf("mailbox: ok\n");
	return 0;
}
REGISTER_CMD(mbox, cmd_mbox, "mailbox self-test");

static int cmd_mq(int argc, char **argv)
{
	mqueue q;
	char buf[64];
	int i;

	if (argc != 1)
		return -1;

	q = mqcreate(4, 64);
	if (q >= MQ_SLOTS) {
		printf("mq: create failed\n");
		return 0;
	}

	for (i = 0; i < 4; i++) {
		char msg[32];
		snprintf(msg, sizeof(msg), "msg-%d", i);
		if (mqsend(q, msg, strlen(msg) + 1) < 0)
			printf("mq: send %d failed\n", i);
	}

	printf("mq: count=%d\n", mqcount(q));
	for (i = 0; i < 4; i++) {
		int n = mqreceive(q, buf, sizeof(buf));
		printf("mq: recv[%d]=%d '%s'\n", i, n, n > 0 ? buf : "");
	}

	mqfree(q);
	printf("mq: ok\n");
	return 0;
}
REGISTER_CMD(mq, cmd_mq, "message queue self-test");
