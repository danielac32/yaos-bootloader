/*
 * ESP32-P4 GPIO / IO_MUX driver.
 *
 * Raw register access, ported from the Xinu ESP32-P4 GPIO driver and adapted
 * to the YaOS <drivers/gpio.h> per-pin API.  Register offsets and pad field
 * positions come from include/asm/mach/esp32p4.h and the Espressif SVD:
 *
 *   GPIO   0x500E0000: OUT 0x04, OUT_W1TS 0x08, OUT_W1TC 0x0C,
 *          OUT1_W1TS 0x14, OUT1_W1TC 0x18, ENABLE 0x20,
 *          ENABLE_W1TS 0x24, ENABLE_W1TC 0x28, ENABLE1_W1TS 0x30,
 *          ENABLE1_W1TC 0x34, IN 0x3C, IN1 0x40, CLOCK_GATE 0x64C,
 *          PINn 0x74 + 4*n (PAD_DRIVER bit 2 = open drain),
 *          FUNCn_OUT_SEL_CFG 0x558 + 4*n.
 *   IO_MUX 0x500E1000: pin n at +4+4*n; WPD=7, WPU=8, IE=9,
 *          DRV=10..11, MCU_SEL=12..14 (1 = plain GPIO).
 */

#include <drivers/gpio.h>
#include <asm/mach/esp32p4.h>
#include <types.h>

#define GPIO_OUT_W1TS_REG	(GPIO_BASE + 0x08UL)
#define GPIO_OUT_W1TC_REG	(GPIO_BASE + 0x0CUL)
#define GPIO_OUT1_W1TS_REG	(GPIO_BASE + 0x14UL)
#define GPIO_OUT1_W1TC_REG	(GPIO_BASE + 0x18UL)
#define GPIO_ENABLE_W1TS_REG	(GPIO_BASE + 0x24UL)
#define GPIO_ENABLE_W1TC_REG	(GPIO_BASE + 0x28UL)
#define GPIO_ENABLE1_W1TS_REG	(GPIO_BASE + 0x30UL)
#define GPIO_ENABLE1_W1TC_REG	(GPIO_BASE + 0x34UL)
#define GPIO_IN_REG		(GPIO_BASE + 0x3CUL)
#define GPIO_IN1_REG		(GPIO_BASE + 0x40UL)
#define GPIO_CLOCK_GATE_REG	(GPIO_BASE + 0x64CUL)
#define GPIO_PIN_REG(pin)	(GPIO_BASE + 0x74UL + 4UL * (pin))
#define GPIO_OUT_SEL_CFG_REG(pin) (GPIO_BASE + 0x558UL + 4UL * (pin))
#define GPIO_IN_SEL_CFG_REG(sig)  (GPIO_BASE + 0x158UL + 4UL * (sig))

#define IO_MUX_PIN_REG(pin)	(IO_MUX_BASE + 4UL + 4UL * (pin))

#define IO_FUN_WPD		(1UL << 7)
#define IO_FUN_WPU		(1UL << 8)
#define IO_FUN_IE		(1UL << 9)
#define IO_FUN_DRV_MASK		(3UL << 10)
#define IO_FUN_DRV_20MA		(2UL << 10)
#define IO_FUN_DRV_40MA		(3UL << 10)
#define IO_MCU_SEL_MASK		(7UL << 12)
#define IO_MCU_SEL_GPIO		(1UL << 12)

#define GPIO_PIN_MAX		54U
#define IO_MUX_PIN_MAX		54U

#define GPIO_PIN_PAD_DRIVER	(1UL << 2)

#define GPIO_OUT_SEL_MASK	0x1FFUL
#define GPIO_OUT_SEL_DEFAULT	256UL
#define GPIO_OEN_SEL		(1UL << 10)

#define GPIO_MAT_OUT_SEL_MASK	0x1FFUL
#define GPIO_MAT_OUT_INV_SEL	(1UL << 9)
#define GPIO_MAT_OUT_OEN_INV_SEL (1UL << 11)
#define GPIO_MAT_IN_SEL_MASK	0x3FUL
#define GPIO_MAT_IN_INV_SEL	(1UL << 6)
#define GPIO_MAT_IN_SIG_IN_SEL	(1UL << 7)
#define GPIO_MAT_CONST_ZERO	0x3EU
#define GPIO_MAT_CONST_ONE	0x3FU

static void gpio_clock_enable(void)
{
	*(volatile uint32_t *)GPIO_CLOCK_GATE_REG = 1;
}

static void gpio_set_dir_raw(unsigned int pin, int output)
{
	volatile uint32_t *out_sel = (volatile uint32_t *)GPIO_OUT_SEL_CFG_REG(pin);
	uint32_t v = *out_sel;

	if (output) {
		v &= ~GPIO_OUT_SEL_MASK;
		v |= GPIO_OUT_SEL_DEFAULT | GPIO_OEN_SEL;
		*out_sel = v;
		if (pin < 32)
			*(volatile uint32_t *)GPIO_ENABLE_W1TS_REG = 1UL << pin;
		else
			*(volatile uint32_t *)GPIO_ENABLE1_W1TS_REG =
				1UL << (pin - 32);
	} else {
		if (pin < 32)
			*(volatile uint32_t *)GPIO_ENABLE_W1TC_REG = 1UL << pin;
		else
			*(volatile uint32_t *)GPIO_ENABLE1_W1TC_REG =
				1UL << (pin - 32);
	}
}

int gpio_init(unsigned int npin, unsigned int flags)
{
	volatile uint32_t *pad;
	uint32_t v;
	unsigned int mode;
	unsigned int alt;

	if (npin > GPIO_PIN_MAX)
		return -1;

	gpio_clock_enable();

	mode = flags & GPIO_MODE_MASK;
	alt = gpio_altfunc_get(flags);

	if (npin <= IO_MUX_PIN_MAX) {
		pad = (volatile uint32_t *)IO_MUX_PIN_REG(npin);
		v = *pad;
		v &= ~(IO_MCU_SEL_MASK | IO_FUN_IE | IO_FUN_DRV_MASK |
		       IO_FUN_WPU | IO_FUN_WPD);

		if (mode == GPIO_MODE_ALT)
			v |= ((alt & 7U) << 12);
		else
			v |= IO_MCU_SEL_GPIO;

		if (flags & GPIO_SPD_FASTEST)
			v |= IO_FUN_DRV_40MA;
		else
			v |= IO_FUN_DRV_20MA;

		/* Keep the input path enabled so gpio_get() can read the pad
		 * back even when it is configured as an output. */
		v |= IO_FUN_IE;

		if (flags & GPIO_CONF_PULLUP)
			v |= IO_FUN_WPU;
		if (flags & GPIO_CONF_PULLDOWN)
			v |= IO_FUN_WPD;

		*pad = v;
	}

	if (npin <= GPIO_PIN_MAX) {
		volatile uint32_t *cfg =
			(volatile uint32_t *)GPIO_PIN_REG(npin);
		uint32_t c = *cfg;

		if (flags & GPIO_CONF_OPENDRAIN)
			c |= GPIO_PIN_PAD_DRIVER;
		else
			c &= ~GPIO_PIN_PAD_DRIVER;
		*cfg = c;
	}

	gpio_set_dir_raw(npin, mode == GPIO_MODE_OUTPUT);

	return 0;
}

void gpio_fini(unsigned int npin)
{
	if (npin > GPIO_PIN_MAX)
		return;

	gpio_init(npin, GPIO_MODE_INPUT);
}

void gpio_put(unsigned int npin, int v)
{
	if (npin > GPIO_PIN_MAX)
		return;

	if (npin < 32) {
		if (v)
			*(volatile uint32_t *)GPIO_OUT_W1TS_REG = 1UL << npin;
		else
			*(volatile uint32_t *)GPIO_OUT_W1TC_REG = 1UL << npin;
	} else {
		if (v)
			*(volatile uint32_t *)GPIO_OUT1_W1TS_REG =
				1UL << (npin - 32);
		else
			*(volatile uint32_t *)GPIO_OUT1_W1TC_REG =
				1UL << (npin - 32);
	}
}

unsigned int gpio_get(unsigned int npin)
{
	uint32_t reg;

	if (npin > GPIO_PIN_MAX)
		return 0;

	reg = (npin < 32) ? *(volatile uint32_t *)GPIO_IN_REG
			  : *(volatile uint32_t *)GPIO_IN1_REG;
	return (reg >> (npin & 31)) & 1U;
}

void gpio_toggle(unsigned int npin)
{
	gpio_put(npin, !gpio_get(npin));
}

void gpio_matrix_out(unsigned int pin, uint32_t sig, int out_inv, int oen_inv)
{
	volatile uint32_t *r = (volatile uint32_t *)GPIO_OUT_SEL_CFG_REG(pin);
	uint32_t v = *r;

	v &= ~(GPIO_MAT_OUT_SEL_MASK | GPIO_MAT_OUT_INV_SEL |
	       GPIO_MAT_OUT_OEN_INV_SEL);
	v |= (sig & GPIO_MAT_OUT_SEL_MASK);
	if (out_inv)
		v |= GPIO_MAT_OUT_INV_SEL;
	if (oen_inv)
		v |= GPIO_MAT_OUT_OEN_INV_SEL;
	*r = v;
}

void gpio_matrix_in(unsigned int pin, uint32_t sig, int inv)
{
	volatile uint32_t *r = (volatile uint32_t *)GPIO_IN_SEL_CFG_REG(sig);
	uint32_t v;

	if (pin == GPIO_MAT_CONST_ZERO) {
		v = GPIO_MAT_IN_SIG_IN_SEL;
	} else if (pin == GPIO_MAT_CONST_ONE) {
		v = GPIO_MAT_IN_SIG_IN_SEL | 1UL;
	} else {
		v = GPIO_MAT_IN_SIG_IN_SEL | (pin & GPIO_MAT_IN_SEL_MASK);
		if (inv)
			v |= GPIO_MAT_IN_INV_SEL;
	}
	*r = v;
}
