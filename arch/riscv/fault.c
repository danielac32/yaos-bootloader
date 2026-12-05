#include <foundation.h>
#include <kernel/init.h>

void ISR_fault(void)
{
	error("fault");
}
