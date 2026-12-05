/*
 * ST7796 320x480 LCD on GPSPI2 (ESP32-P4).
 *
 * Ported from the Xinu ESP32-P4 LCD device.  The driver owns SPI2, its
 * pads, CS/DC/RST/backlight and the panel sequence; callers use the
 * drawing functions below.  A reentrant monitor serializes a window plus
 * its pixel stream between tasks.
 */

#ifndef __DRIVERS_LCD_H__
#define __DRIVERS_LCD_H__

#include <stdbool.h>
#include <stdint.h>
#include <board.h>

#define LCD_W			LCD_WIDTH
#define LCD_H			LCD_HEIGHT
#define LCD_TEXT_W		8
#define LCD_TEXT_H		16

#define RGB565(r, g, b) \
	(uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))

#define C_BLACK		0x0000
#define C_WHITE		0xFFFF
#define C_RED		0xF800
#define C_GREEN		0x07E0
#define C_BLUE		0x001F
#define C_YELLOW	0xFFE0
#define C_CYAN		0x07FF
#define C_MAGENTA	0xF81F
#define C_GRAY		0x8410
#define C_DARKBLUE	0x0008
#define C_AMBER		0xFDE0

/* Portrait orientations (MADCTL), named after the reference drivers. */
#define LCD_ROT_BGR	0
#define LCD_ROT_MY_MX	2
#define LCD_ROT_MX	4
#define LCD_ROT_MY	6
#define LCD_ROT_DEFAULT	LCD_ROT_BGR

struct lcd_rect {
	int x, y, w, h;
	uint16_t color;
};

struct lcd_pixel {
	int x, y;
	uint16_t color;
};

struct lcd_text {
	const char *s;
	int x, y;
	uint16_t fg, bg;
};

struct lcd_blit {
	int x, y, w, h;
	const uint16_t *img;
};

/* Bring up SPI2, the panel lines and the ST7796.  Idempotent. */
int lcd_init(void);
bool lcd_present(void);

int lcd_orient(uint8_t rot);
void lcd_backlight(bool on);
void lcd_fill(uint16_t color);
void lcd_fill_rect(int x, int y, int w, int h, uint16_t color);
void lcd_pixel(int x, int y, uint16_t color);
void lcd_text(const char *s, int x, int y, uint16_t fg, uint16_t bg);
void lcd_blit(int x, int y, int w, int h, const uint16_t *img);
void lcd_demo(void);
void lcd_set_clock(uint32_t hz);

/* Measure full-frame throughput.  Returns milliseconds per frame. */
uint32_t lcd_speed(int iters);

/* /dev/lcd0 ioctl requests. */
#define LCD_CTRL_BACKLIGHT	0x01	/* data = int * (0/1) */
#define LCD_CTRL_FILL		0x02	/* data = uint16_t * */
#define LCD_CTRL_RECT		0x03	/* data = struct lcd_rect * */
#define LCD_CTRL_PIXEL		0x04	/* data = struct lcd_pixel * */
#define LCD_CTRL_TEXT		0x05	/* data = struct lcd_text * */
#define LCD_CTRL_BLIT		0x06	/* data = struct lcd_blit * */
#define LCD_CTRL_DEMO		0x07	/* no data */
#define LCD_CTRL_ORIENT		0x08	/* data = int * */
#define LCD_CTRL_SPEED		0x09	/* data = int * iterations */
#define LCD_CTRL_CLOCK		0x0A	/* data = uint32_t * Hz, 0 = default */

#endif /* __DRIVERS_LCD_H__ */
