/*
 * Public LCD entry points.
 *
 * The low-level ST7796, SPI2 and pad code lives beside this file.  This is
 * the task-facing layer: it creates the reentrant monitor and wraps each
 * operation so a window and its pixel stream cannot interleave with
 * another task's drawing.
 */

#include <drivers/lcd.h>
#include <kernel/lock.h>
#include <kernel/monitor.h>
#include <asm/mach/esp32p4.h>
#include <stddef.h>
#include "lcdhw.h"

static monitor lcd_mon = MON_NMON;
static bool lcd_ready;

static int lcd_init_locked(void)
{
	if (lcd_ready)
		return 0;

	lcdSpiInit(SPI2_BASE, LCD_SPI_HZ);
	if (!lcdPanelInit())
		return -1;

	lcd_ready = true;
	return 0;
}

int lcd_init(void)
{
	int rc;

	if (lcd_ready)
		return 0;

	if (MON_ISBAD(lcd_mon)) {
		lcd_mon = moncreate();
		if (MON_ISBAD(lcd_mon))
			return -1;
	}

	if (monlock(lcd_mon) < 0)
		return -1;

	rc = lcd_init_locked();
	monunlock(lcd_mon);
	return rc;
}

bool lcd_present(void)
{
	return lcd_ready;
}

static int lcd_lock(void)
{
	if (lcd_init() < 0)
		return -1;

	return monlock(lcd_mon);
}

static void lcd_unlock(void)
{
	monunlock(lcd_mon);
}

int lcd_orient(uint8_t rot)
{
	int rc;

	if (lcd_lock() < 0)
		return -1;

	rc = lcdPanelOrient(rot) ? 0 : -1;
	lcd_unlock();
	return rc;
}

void lcd_backlight(bool on)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelBacklight(on);
	lcd_unlock();
}

void lcd_fill(uint16_t color)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelFill(color);
	lcd_unlock();
}

void lcd_fill_rect(int x, int y, int w, int h, uint16_t color)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelFillRect(x, y, w, h, color);
	lcd_unlock();
}

void lcd_pixel(int x, int y, uint16_t color)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelPixel(x, y, color);
	lcd_unlock();
}

void lcd_text(const char *s, int x, int y, uint16_t fg, uint16_t bg)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelText(s, x, y, fg, bg);
	lcd_unlock();
}

void lcd_blit(int x, int y, int w, int h, const uint16_t *img)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelBlit(x, y, w, h, img);
	lcd_unlock();
}

void lcd_demo(void)
{
	if (lcd_lock() < 0)
		return;

	lcdPanelDemo();
	lcd_unlock();
}

void lcd_set_clock(uint32_t hz)
{
	if (lcd_lock() < 0)
		return;

	lcdSpiSetClock(hz);
	lcd_unlock();
}

uint32_t lcd_speed(int iters)
{
	uint32_t ms;

	if (lcd_lock() < 0)
		return 0;

	ms = lcdPanelSpeed(iters);
	lcd_unlock();
	return ms;
}
