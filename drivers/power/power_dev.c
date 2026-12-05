/*
 * /dev/power0: VFS interface for the AXP2101 PMIC.
 */

#include <drivers/power.h>
#include <fs/fs.h>
#include <kernel/device.h>
#include <kernel/module.h>
#include <stddef.h>

static int power_vfs_open(struct inode *inode, struct file *file)
{
	(void)inode;
	(void)file;

	return power_init() ? 0 : -1;
}

static size_t power_vfs_read(struct file *file, void *buf, size_t len)
{
	int percent;

	(void)file;

	if (!buf || !len)
		return 0;

	percent = power_percent();
	if (percent < 0)
		return 0;

	((uint8_t *)buf)[0] = (uint8_t)percent;
	return 1;
}

static size_t power_vfs_write(struct file *file, void *buf, size_t len)
{
	(void)file;
	(void)buf;
	(void)len;

	/* El PMIC no tiene escritura de datos; sus acciones van por ioctl. */
	return len;
}

static int power_vfs_close(struct file *file)
{
	(void)file;

	return 0;
}

static int power_vfs_ioctl(struct file *file, int request, void *data)
{
	(void)file;

	switch (request) {
	case POWER_CTRL_INFO:
		if (!data)
			return -1;
		return power_info((power_info_t *)data) ? 0 : -1;

	case POWER_CTRL_PERCENT:
		return power_percent();

	case POWER_CTRL_SHUTDOWN:
		return power_shutdown() ? 0 : -1;

	case POWER_CTRL_RESET:
		return power_reset() ? 0 : -1;

	default:
		return -1;
	}
}

static struct file_operations power_ops = {
	.open	= power_vfs_open,
	.read	= power_vfs_read,
	.write	= power_vfs_write,
	.close	= power_vfs_close,
	.seek	= NULL,
	.ioctl	= power_vfs_ioctl,
	.readdir	= NULL,
};

static void register_power_device(void)
{
	mkdev(0, 0, &power_ops, "power");
}
DEVICE_INIT(register_power_device);
