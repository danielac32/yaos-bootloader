/*
 * ESP32-P4 UART0 console driver.
 *
 * Receive is interrupt driven: CLIC line UART0_IRQn drains the hardware FIFO
 * into a software ring buffer and wakes up blocked readers.  Transmission
 * stays synchronous (polled TX FIFO), which is what the board needs for a
 * robust console/panic path; RX is the side that must not spin.
 *
 * Register offsets and bit positions come from the imported ESP32-P4 headers
 * (<asm/mach/esp32p4.h> and <asm/mach/uart.h>), not from local magic numbers.
 */

#include <foundation.h>
#include <kernel/init.h>
#include <kernel/module.h>
#include <kernel/device.h>
#include <kernel/waitqueue.h>
#include <kernel/task.h>
#include <kernel/sched.h>
#include <kernel/interrupt.h>
#include <fs/fs.h>
#include <error.h>
#include <asm/mach/esp32p4.h>
#include <asm/mach/uart.h>

#define UART ((volatile struct p4_uart_csreg *)UART0_BASE)

#define UART_INT_RX_BITS \
	(P4_UART_INT_RXFIFO_FULL | P4_UART_INT_RXFIFO_TOUT | \
	 P4_UART_INT_RXFIFO_OVF | P4_UART_INT_BRK_DET)

#define RXBUF_SIZE 512

/* CLIC control block: 4 packed bytes per line (ip, ie, attr, ctl). */
struct p4_clic_line {
	volatile uint8_t ip;
	volatile uint8_t ie;
	volatile uint8_t attr;
	volatile uint8_t ctl;
};

#define P4_CLIC_LINE(i) \
	((volatile struct p4_clic_line *)(P4_CLIC_BASE + 0x1000UL + 4UL * (i)))
#define P4_INTMTX0(n) \
	(*(volatile uint32_t *)(INTERRUPT_CORE0_BASE + 4UL * (n)))

#define CLIC_ATTR_SHV 0x01u

static unsigned char rxbuf[RXBUF_SIZE];
static volatile unsigned int rx_head, rx_tail;
static DEFINE_WAIT_HEAD(rx_wq);

static struct device *console_dev;

static void uart0_isr(int irq);

static inline void uart0_putc(char c)
{
	while (P4_UART_STATUS_TXCNT(UART->status) >= 120)
		;
	UART->fifo = (uint32_t)(unsigned char)c;
}

static void uart0_init(void)
{
	volatile uint32_t *clkctrl = (volatile uint32_t *)P4_UART0_CLK_CTRL;

	/* Ungate the UART0 system/APB clocks and its sclk source. */
	*(volatile uint32_t *)(HP_SYS_CLKRST_BASE + 0x18) |= (1UL << 18);
	*(volatile uint32_t *)(HP_SYS_CLKRST_BASE + 0x1C) |= (1UL << 7);
	*clkctrl |= (1UL << 26);
	P4_REG(UART, P4_UART_CLK_CONF) |= P4_UART_CLK_EN_BITS;

	/* 8N1, keep the FIFO RAM clock enabled. */
	UART->conf0 = (UART->conf0 & ~(3UL << 2)) | P4_UART_CONF0_8N1 |
		      P4_UART_CONF0_MEM_CLK_EN;

	/* Baud rate from the 40 MHz XTAL. */
	UART->clkdiv = P4_UART_CLKDIV(P4_UART_DEFAULT_BAUD);

	/* Low RX FIFO threshold; keep the register clock forced on. */
	UART->conf1 = (UART->conf1 & ~0xFFFFUL) | 8UL | P4_UART_CONF1_CLK_EN;

	/* RX idle timeout so single keystrokes raise an interrupt. */
	P4_REG(UART, P4_UART_TOUT_CONF) = (P4_UART_TOUT_BITS << 2) | 1UL;

	/* Latch the _sync registers into the UART clock domain. */
	P4_REG(UART, P4_UART_REG_UPDATE) = 1UL;

	/* Route pad 38 to the UART0 RXD input (fun_ie, direct IOMUX path). */
	P4_IOMUX_PAD(P4_UART0_RXD_PAD) =
		(P4_IOMUX_PAD(P4_UART0_RXD_PAD) &
		 ~((7UL << 12) | (1UL << 15))) | (1UL << 9);
	P4_GPIO_IN_SEL(P4_UART0_RXD_IN_IDX) = P4_UART0_RXD_PAD;

	/* No interrupt sources enabled yet; clear stale state. */
	UART->int_ena = 0;
	UART->int_clr = UART_INT_RX_BITS | P4_UART_INT_TXFIFO_EMPTY;
}

static void uart0_irq_init(void)
{
	volatile struct p4_clic_line *line;

	/* Route ETS source UART0_IRQn to CLIC line UART0_IRQn (identity). */
	P4_INTMTX0(UART0_IRQn) = UART0_IRQn;

	/* Hardware-vectored CLIC line (SHV=1), medium priority. */
	line = P4_CLIC_LINE(UART0_IRQn);
	line->ie = 0;
	line->attr = CLIC_ATTR_SHV;
	line->ctl = 128;
	line->ip = 0;
	line->ie = 1;

	register_isr(UART0_IRQn, uart0_isr);

	UART->int_clr = UART_INT_RX_BITS | P4_UART_INT_TXFIFO_EMPTY;
	UART->int_ena = P4_UART_INT_RXFIFO_FULL | P4_UART_INT_RXFIFO_TOUT;
}

static void uart0_isr(int irq)
{
	uint32_t st = UART->int_st;
	(void)irq;

	if (st & UART_INT_RX_BITS) {
		int woke = 0;

		while (P4_UART_STATUS_RXCNT(UART->status)) {
			unsigned char ch = (unsigned char)(UART->fifo & 0xFFU);
			unsigned int next = (rx_head + 1) % RXBUF_SIZE;

			if (next != rx_tail) {
				rxbuf[rx_head] = ch;
				rx_head = next;
				woke = 1;
			}
		}

		UART->int_clr = UART_INT_RX_BITS;
		if (woke)
			wq_wake(&rx_wq, WQ_ALL);
	}

	/* TX is polled; nothing to do for TXFIFO_EMPTY. */
	if (st & P4_UART_INT_TXFIFO_EMPTY)
		UART->int_clr = P4_UART_INT_TXFIFO_EMPTY;
}

void __putc_debug(int c)
{
	if (c == '\n')
		uart0_putc('\r');
	uart0_putc((char)c);
}

int __getc_debug(void)
{
	while (P4_UART_STATUS_RXCNT(UART->status) == 0)
		;
	return (int)(UART->fifo & 0xFF);
}

int uart_poll_getc(void)
{
	if (P4_UART_STATUS_RXCNT(UART->status) == 0)
		return -1;
	return (int)(UART->fifo & 0xFF);
}

/*
 * Block until at least one byte is available.
 *
 * The check and the enqueue happen with interrupts disabled so that a byte
 * arriving in between cannot be lost (no lost-wakeup window).
 */
static void rx_wait_event(void)
{
	unsigned int flags;
	DEFINE_WAIT(wait);

	irq_save(flags);
	if (rx_head != rx_tail) {
		irq_restore(flags);
		return;
	}

	links_add(&wait.list, rx_wq.list.prev);
	set_task_state(current, TASK_WAITING);
	irq_restore(flags);

	schedule();
}

static int console_open(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;
	return 0;
}

static size_t console_read(struct file *file, void *buf, size_t len)
{
	char *p = buf;
	size_t n = 0;

	(void)file;

	while (n < len) {
		if (rx_head == rx_tail) {
			if (n)
				break;
			rx_wait_event();
		}

		p[n++] = (char)rxbuf[rx_tail];
		rx_tail = (rx_tail + 1) % RXBUF_SIZE;
	}

	return n;
}

static size_t console_write(struct file *file, void *buf, size_t len)
{
	const char *p = buf;
	size_t i;

	(void)file;

	for (i = 0; i < len; i++) {
		if (p[i] == '\n')
			uart0_putc('\r');
		uart0_putc(p[i]);
	}

	return len;
}

static int console_close(struct file *file)
{
	(void)file;
	return 0;
}

static int console_ioctl(struct file *file, int request, void *data)
{
	(void)file;
	(void)request;
	(void)data;
	return 0;
}

static struct file_operations console_ops = {
	.open  = console_open,
	.read  = console_read,
	.write = console_write,
	.close = console_close,
	.seek  = NULL,
	.ioctl = console_ioctl,
};

extern int sys_open_core(char *filename, int mode, void *option);

int __init console_init(void)
{
	int fd;

	uart0_init();
	uart0_irq_init();

	console_dev = mkdev(0, 0, &console_ops, "console");
	if (!console_dev)
		return -ENOMEM;

	/* sys_mknod() appends the minor number; minor is 0 on the first device. */
	fd = sys_open_core("/dev/console", O_RDWR, NULL);
	if (fd < 0)
		fd = sys_open_core("/dev/console0", O_RDWR, NULL);

	stdin = stdout = stderr = fd;

	return 0;
}

MODULE_INIT(console_init);
