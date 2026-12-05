/*
 * /dev/touch0: VFS interface for the FT6336 panel.
 */

#include <drivers/touch.h>
#include <fs/fs.h>
#include <kernel/device.h>
#include <kernel/module.h>
#include <stddef.h>

static int touch_vfs_open(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;

	if (touch_present())
		return 0;

	return touch_init() ? 0 : -1;
}

static size_t touch_vfs_read(struct file *file, void *buf, size_t len)
{
	int n;

	(void)file;

	if (!buf || !len)
		return 0;

	n = touch_read((touch_point_t *)buf, (int)len);
	return (n > 0) ? (size_t)n : 0;
}

static size_t touch_vfs_write(struct file *file, void *buf, size_t len)
{
	(void)file;
	(void)buf;
	(void)len;

	/* El panel es de solo lectura; el control viaja por ioctl. */
	return 0;
}

static int touch_vfs_close(struct file *file)
{
	(void)file;

	return 0;
}

static int touch_vfs_ioctl(struct file *file, int request, void *data)
{
	(void)file;
	(void)data;

	switch (request) {
	case TOUCH_CTRL_REINIT:
		return touch_init() ? 0 : -1;

	case TOUCH_CTRL_TYPE:
		return (int)touch_type();

	default:
		return -1;
	}
}

static struct file_operations touch_ops = {
	.open	= touch_vfs_open,
	.read	= touch_vfs_read,
	.write	= touch_vfs_write,
	.close	= touch_vfs_close,
	.seek	= NULL,
	.ioctl	= touch_vfs_ioctl,
	.readdir = NULL,
};

static void register_touch_device(void)
{
	mkdev(0, 0, &touch_ops, "touch");
}
DEVICE_INIT(register_touch_device);
