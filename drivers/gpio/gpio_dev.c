/*
 * /dev/gpio0: VFS interface for the ESP32-P4 GPIO driver.
 *
 * The device file owns a gpio_req transaction, so the file operations are
 * coherent: open allocates the transaction, write()/read() use it, ioctl()
 * updates it before dispatching the selected operation, and close() releases
 * it.
 */

#include <drivers/gpio.h>
#include <fs/fs.h>
#include <kernel/device.h>
#include <kernel/module.h>
#include <kernel/mm.h>
#include <stddef.h>

static int gpio_vfs_open(struct inode *inode, struct file *file)
{
	struct gpio_req *req;

	(void)inode;

	file->option = kmalloc(sizeof(struct gpio_req));
	if (!file->option)
		return -1;

	req = file->option;
	req->pin = 0;
	req->flags = 0;
	req->value = 0;

	return 0;
}

static int gpio_vfs_close(struct file *file)
{
	if (file->option) {
		kfree(file->option);
		file->option = NULL;
	}

	return 0;
}

static size_t gpio_vfs_write(struct file *file, void *buf, size_t len)
{
	struct gpio_req *req = file->option;

	if (!req || req->pin == 0 || !buf)
		return 0;

	req->value = ((int)((uint8_t *)buf)[0]) != 0;
	gpio_put(req->pin, req->value);

	return len;
}

static size_t gpio_vfs_read(struct file *file, void *buf, size_t len)
{
	struct gpio_req *req = file->option;
	uint8_t value;

	(void)len;

	if (!req || req->pin == 0 || !buf)
		return 0;

	value = (uint8_t)gpio_get(req->pin);
	((uint8_t *)buf)[0] = value;
	return 1;
}

static int gpio_vfs_ioctl(struct file *file, int request, void *data)
{
	struct gpio_req *req = file->option;

	if (!req)
		return -1;

	if (data) {
		struct gpio_req *r = (struct gpio_req *)data;
		*req = *r;
	}

	switch (request) {
	case GPIO_CTRL_GET:
		return (int)gpio_get(req->pin);

	case GPIO_CTRL_SET:
		gpio_put(req->pin, req->value != 0);
		return 0;

	case GPIO_CTRL_MODE:
		return gpio_init(req->pin, req->flags) < 0 ? -1 : 0;

	case GPIO_CTRL_TOGGLE:
		gpio_toggle(req->pin);
		return 0;

	default:
		return -1;
	}
}

static struct file_operations gpio_ops = {
	.open	= gpio_vfs_open,
	.read	= gpio_vfs_read,
	.write	= gpio_vfs_write,
	.close	= gpio_vfs_close,
	.seek	= NULL,
	.ioctl	= gpio_vfs_ioctl,
	.readdir = NULL,
};

static void register_gpio_device(void)
{
	mkdev(0, 0, &gpio_ops, "gpio");
}
DEVICE_INIT(register_gpio_device);
