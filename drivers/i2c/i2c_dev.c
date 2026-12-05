/*
 * /dev/i2c0: the VFS face of the I2C0 master.
 *
 * Shell commands and other user-visible code talk to this node instead of
 * including the raw driver.  Kernel drivers that sit on the same bus (PMIC,
 * touch, codec) can still use <drivers/i2c.h> directly; the bus monitor is
 * shared by both paths.
 */

#include <drivers/i2c.h>
#include <fs/fs.h>
#include <kernel/device.h>
#include <kernel/module.h>
#include <kernel/mm.h>
#include <stddef.h>

static int i2c_vfs_open(struct inode *inode, struct file *file)
{
	struct i2c_req *req;

	(void)inode;

	file->option = kmalloc(sizeof(struct i2c_req));
	if (!file->option)
		return -1;

	req = file->option;
	req->addr = 0;
	req->reg = 0;
	req->buf = NULL;
	req->len = 0;

	return 0;
}

static int i2c_vfs_close(struct file *file)
{
	if (file->option) {
		kfree(file->option);
		file->option = NULL;
	}

	return 0;
}

static size_t i2c_vfs_write(struct file *file, void *buf, size_t len)
{
	struct i2c_req *req = file->option;

	if (!req || !buf)
		return 0;

	req->buf = (uint8_t *)buf;
	req->len = len;

	if (!i2c_write((uint8_t)req->addr, req->buf, req->len))
		return 0;

	return len;
}

static size_t i2c_vfs_read(struct file *file, void *buf, size_t len)
{
	struct i2c_req *req = file->option;

	if (!req || !buf)
		return 0;

	req->buf = (uint8_t *)buf;
	req->len = len;

	if (!i2c_read((uint8_t)req->addr, req->buf, req->len))
		return 0;

	return len;
}

static int i2c_vfs_ioctl(struct file *file, int request, void *data)
{
	struct i2c_req *req = file->option;

	if (!req)
		return -1;

	if (data) {
		struct i2c_req *r = (struct i2c_req *)data;
		*req = *r;
	}

	switch (request) {
	case I2C_CTRL_PROBE:
		if (i2c_probe((uint8_t)req->addr))
			return 1;
		return (i2c_last_error() == I2C_ERR_NACK) ? 0 : -1;

	case I2C_CTRL_WRITE:
		if (!req->buf || !req->len)
			return -1;
		return i2c_write((uint8_t)req->addr, req->buf, req->len) ? 0 : -1;

	case I2C_CTRL_READ:
		if (!req->buf || !req->len)
			return -1;
		return i2c_read((uint8_t)req->addr, req->buf, req->len) ? 0 : -1;

	case I2C_CTRL_WRITE_REG8:
		if (!req->buf)
			return -1;
		return i2c_write_reg8((uint8_t)req->addr, (uint8_t)req->reg,
				      req->buf[0]) ? 0 : -1;

	case I2C_CTRL_READ_REGS:
		if (!req->buf || !req->len)
			return -1;
		return i2c_read_regs((uint8_t)req->addr, (uint8_t)req->reg,
				     req->buf, req->len) ? 0 : -1;

	case I2C_CTRL_WRITE_REG16:
		if (!req->buf)
			return -1;
		return i2c_write_reg16((uint8_t)req->addr, req->reg,
			       req->buf[0]) ? 0 : -1;

	case I2C_CTRL_READ_REGS16:
		if (!req->buf || !req->len)
			return -1;
		return i2c_read_regs16((uint8_t)req->addr, req->reg,
				       req->buf, req->len) ? 0 : -1;

	default:
		return -1;
	}
}

static struct file_operations i2c_ops = {
	.open	= i2c_vfs_open,
	.read	= i2c_vfs_read,
	.write	= i2c_vfs_write,
	.close	= i2c_vfs_close,
	.seek	= NULL,
	.ioctl	= i2c_vfs_ioctl,
	.readdir	= NULL,
};

static void register_i2c_device(void)
{
	mkdev(0, 0, &i2c_ops, "i2c");
}
DEVICE_INIT(register_i2c_device);
