/*
 * FT6336 capacitive touch driver.
 *
 * Ported from Xinu device/touch/touch.c to the YaOS GPIO and I2C APIs.  The
 * controller shares I2C0 with the PMIC and the audio codec; i2c_read_regs()
 * takes the bus monitor for each report block.
 */

#include <board.h>
#include <drivers/gpio.h>
#include <drivers/i2c.h>
#include <drivers/touch.h>
#include <kernel/timer.h>
#include <stddef.h>

#define FT_TD_STATUS		0x02	/* low nibble: points reported */
#define FT_POINT_STRIDE		6	/* XH XL YH YL WEIGHT MISC */

/* Settling times after the reset pulse, in milliseconds. */
#define FT_RST_HOLD_MS		20
#define FT_RST_SETTLE_MS	50

static touch_type_t touch_ctrl = TOUCH_NONE;
static uint8_t touch_addr;

bool touch_init(void)
{
	touch_ctrl = TOUCH_NONE;
	touch_addr = 0;

	/* The module has no pull-up on RST, so the line can stay low across a
	 * reboot and the controller will not answer until it is pulsed. */
	gpio_init(TP_RST, GPIO_MODE_OUTPUT);
	gpio_put(TP_RST, 0);
	mdelay(FT_RST_HOLD_MS);
	gpio_put(TP_RST, 1);
	mdelay(FT_RST_SETTLE_MS);

	if (!i2c_probe(TOUCH_ADDR_FT6336))
		return false;

	touch_addr = TOUCH_ADDR_FT6336;
	touch_ctrl = TOUCH_FT6336;
	return true;
}

bool touch_present(void)
{
	return touch_ctrl != TOUCH_NONE;
}

touch_type_t touch_type(void)
{
	return touch_ctrl;
}

int touch_read(touch_point_t *pts, int cap)
{
	uint8_t raw[1 + TOUCH_MAX_POINTS * FT_POINT_STRIDE];
	uint8_t reported;
	uint8_t want;
	uint8_t i;

	if (pts == NULL || cap <= 0 || touch_ctrl == TOUCH_NONE)
		return 0;

	want = (cap > TOUCH_MAX_POINTS) ? TOUCH_MAX_POINTS : (uint8_t)cap;

	if (!i2c_read_regs(touch_addr, FT_TD_STATUS, raw,
			   1U + FT_POINT_STRIDE * want))
		return 0;

	reported = raw[0] & 0x0FU;
	if (reported > want)
		reported = want;

	for (i = 0; i < reported; i++) {
		const uint8_t *p = &raw[1 + FT_POINT_STRIDE * i];

		pts[i].x = (uint16_t)(((p[0] & 0x0FU) << 8) | p[1]);
		pts[i].y = (uint16_t)(((p[2] & 0x0FU) << 8) | p[3]);
		pts[i].id = (uint8_t)((p[2] >> 4) & 0x0FU);
	}

	return reported;
}
