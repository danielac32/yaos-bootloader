#include <kernel/init.h>
#include <kernel/mailbox.h>
#include <kernel/mqueue.h>

static void __init ipc_init(void)
{
	mailboxInit();
	mqueueInit();
}
REGISTER_INIT(ipc_init, 1);
