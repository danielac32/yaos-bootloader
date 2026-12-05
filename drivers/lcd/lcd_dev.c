/*
 * /dev/lcd0: VFS interface for the ST7796 panel.
 */

#include <drivers/lcd.h>
#include <fs/fs.h>
#include <kernel/device.h>
#include <kernel/module.h>
#include <stddef.h>

static int lcd_vfs_open(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;

	return lcd_init();
}

static size_t lcd_vfs_read(struct file *file, void *buf, size_t len)
{
	(void)file;
	(void)buf;
	(void)len;

	/* El panel es controlado por ioctl; no hay datos de framebuffer. */
	return 0;
}

static size_t lcd_vfs_write(struct file *file, void *buf, size_t len)
{
	(void)file;
	(void)buf;
	(void)len;

	/* El panel es controlado por ioctl; no hay escritura de datos. */
	return 0;
}

static int lcd_vfs_close(struct file *file)
{
	(void)file;

	return 0;
}

static int lcd_vfs_ioctl(struct file *file, int request, void *data)
{
	const struct lcd_rect *rect;
	const struct lcd_pixel *pixel;
	const struct lcd_text *text;
	const struct lcd_blit *blit;

	(void)file;

	switch (request) {
	case LCD_CTRL_BACKLIGHT:
		if (!data)
			return -1;
		lcd_backlight(*(const int *)data != 0);
		return 0;

	case LCD_CTRL_FILL:
		if (!data)
			return -1;
		lcd_fill(*(const uint16_t *)data);
		return 0;

	case LCD_CTRL_RECT:
		rect = data;
		if (!rect)
			return -1;
		lcd_fill_rect(rect->x, rect->y, rect->w, rect->h,
			      rect->color);
		return 0;

	case LCD_CTRL_PIXEL:
		pixel = data;
		if (!pixel)
			return -1;
		lcd_pixel(pixel->x, pixel->y, pixel->color);
		return 0;

	case LCD_CTRL_TEXT:
		text = data;
		if (!text || !text->s)
			return -1;
		lcd_text(text->s, text->x, text->y, text->fg, text->bg);
		return 0;

	case LCD_CTRL_BLIT:
		blit = data;
		if (!blit || !blit->img)
			return -1;
		lcd_blit(blit->x, blit->y, blit->w, blit->h, blit->img);
		return 0;

	case LCD_CTRL_DEMO:
		lcd_demo();
		return 0;

	case LCD_CTRL_ORIENT:
		if (!data)
			return -1;
		return lcd_orient((uint8_t)*(const int *)data);

	case LCD_CTRL_SPEED: {
		uint32_t ms;

		if (!data)
			return -1;
		ms = lcd_speed(*(const int *)data);
		return ms ? (int)ms : -1;
	}

	case LCD_CTRL_CLOCK:
		if (!data)
			return -1;
		lcd_set_clock(*(const uint32_t *)data);
		return 0;

	default:
		return -1;
	}
}

static struct file_operations lcd_ops = {
	.open	= lcd_vfs_open,
	.read	= lcd_vfs_read,
	.write	= lcd_vfs_write,
	.close	= lcd_vfs_close,
	.seek	= NULL,
	.ioctl	= lcd_vfs_ioctl,
	.readdir = NULL,
};

static void register_lcd_device(void)
{
	mkdev(0, 0, &lcd_ops, "lcd");
}
DEVICE_INIT(register_lcd_device);
