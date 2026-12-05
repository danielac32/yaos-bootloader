/*
 * I2C0 master bus for the ESP32-P4.
 *
 * The controller is polled from a reentrant YaOS monitor, so every public
 * transaction can be called from any task.  The raw transactions are the
 * Xinu ESP32-P4 sequence (COMD0..COMD7 + FIFOs).
 */

#ifndef __DRIVERS_I2C_H__
#define __DRIVERS_I2C_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Initialize the controller, GPIO 7/8 and the bus monitor. */
int i2c_init(void);

/* True if a device acknowledges its 7-bit address. */
bool i2c_probe(uint8_t dev);

/* Complete START/STOP transactions. */
bool i2c_write(uint8_t dev, const uint8_t *data, size_t len);
bool i2c_read(uint8_t dev, uint8_t *data, size_t len);

/* 8-bit register helpers. */
bool i2c_write_reg8(uint8_t dev, uint8_t reg, uint8_t val);
bool i2c_read_regs(uint8_t dev, uint8_t reg, uint8_t *buf, size_t len);

/* 16-bit big-endian register helpers (GT911, etc.). */
bool i2c_write_reg16(uint8_t dev, uint16_t reg, uint8_t val);
bool i2c_read_regs16(uint8_t dev, uint16_t reg, uint8_t *buf, size_t len);

/* Hold the bus across several transactions.  The monitor is recursive, so
 * transactions can still be issued while it is held by the same task. */
int i2c_bus_lock(void);
void i2c_bus_unlock(void);

/* Last transaction error (I2C_ERR_*). */
#define I2C_ERR_NONE		0
#define I2C_ERR_NACK		1
#define I2C_ERR_BUS_TIMEOUT	2
#define I2C_ERR_ARBITRATION	3
#define I2C_ERR_STUCK		4
int i2c_last_error(void);

/*
 * VFS interface: /dev/i2c0, request passed to ioctl().
 *
 * The user-visible path never calls the raw functions above.  Kernel
 * drivers may use them directly; user code goes through the device node so
 * the same bus monitor, error reporting and future SMP locking apply.
 */
struct i2c_req {
	uint16_t addr;		/* 7-bit device address */
	uint16_t reg;		/* register for the _REG* commands */
	uint8_t *buf;		/* payload / destination */
	size_t len;		/* payload length */
};

#define I2C_CTRL_PROBE		0x01	/* req->addr; returns 1/0/-1 */
#define I2C_CTRL_WRITE		0x02	/* req->buf, req->len */
#define I2C_CTRL_READ		0x03	/* req->buf, req->len */
#define I2C_CTRL_WRITE_REG8	0x04	/* req->reg, req->buf[0] */
#define I2C_CTRL_READ_REGS	0x05	/* req->reg, req->buf, req->len */
#define I2C_CTRL_WRITE_REG16	0x06	/* req->reg, req->buf[0] */
#define I2C_CTRL_READ_REGS16	0x07	/* req->reg, req->buf, req->len */
#define I2C_CTRL_SET_ADDR	0x08	/* req->addr; selects the endpoint */

#endif /* __DRIVERS_I2C_H__ */
