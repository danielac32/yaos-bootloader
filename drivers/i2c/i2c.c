/*
 * I2C0 master for the ESP32-P4.
 *
 * Ported from Xinu device/i2c/i2c.c and adapted to YaOS:
 *   - GPIO/pad setup through <drivers/gpio.h>
 *   - timeouts through the YaOS tick/timer primitives
 *   - bus serialization through the YaOS kernel monitor
 *
 * The controller is the standard Espressif I2C IP (COMD0-7 + FIFOs), polled
 * with no interrupts and no DMA.
 */

#include <board.h>
#include <drivers/i2c.h>
#include <drivers/gpio.h>
#include <kernel/monitor.h>
#include <kernel/systick.h>
#include <kernel/timer.h>
#include <asm/mach/esp32p4.h>

/* op_code values in the P4 I2C controller. */
#define I2C_OP_RSTART	6U
#define I2C_OP_WRITE	1U
#define I2C_OP_READ	3U
#define I2C_OP_STOP	2U
#define I2C_OP_END	4U

#define I2C_TIMEOUT_MS	50U

/* I2C0 register offsets. */
#define I2C_SCL_LOW_PERIOD	0x00
#define I2C_CTR			0x04
#define I2C_SR			0x08
#define I2C_TO			0x0C
#define I2C_FIFO_CONF		0x18
#define I2C_DATA		0x1C
#define I2C_INT_RAW		0x20
#define I2C_INT_CLR		0x24
#define I2C_SDA_HOLD		0x30
#define I2C_SDA_SAMPLE		0x34
#define I2C_SCL_HIGH_PERIOD	0x38
#define I2C_SCL_START_HOLD	0x40
#define I2C_SCL_RSTART_SETUP	0x44
#define I2C_SCL_STOP_HOLD	0x48
#define I2C_SCL_STOP_SETUP	0x4C
#define I2C_COMD_BASE		0x58

#define I2C0_REG(off) \
	(*(volatile uint32_t *)(I2C0_BASE + (off)))

#define I2C_CTR_FORCE_OUTS	0x07U
#define I2C_CTR_RX_FULL_ACK	(1U << 3)
#define I2C_CTR_MS_MODE		(1U << 4)
#define I2C_CTR_TRANS_START	(1U << 5)
#define I2C_CTR_TX_LSB_FIRST	(1U << 6)
#define I2C_CTR_RX_LSB_FIRST	(1U << 7)
#define I2C_CTR_ARBITRATION_EN	(1U << 9)
#define I2C_CTR_FSM_RST		(1U << 10)
#define I2C_CTR_CONF_UPGATE	(1U << 11)

#define I2C_TO_VALUE_MASK	0x1FU
#define I2C_TO_EN		(1U << 5)
#define I2C_FIFO_RX_RST		(1U << 12)
#define I2C_FIFO_TX_RST		(1U << 13)
#define I2C_INT_NACK		(1U << 10)
#define I2C_INT_TRANS_COMPLETE	(1U << 7)
#define I2C_INT_TIME_OUT	(1U << 8)
#define I2C_INT_ARB_LOST	(1U << 5)
#define I2C_INT_END_DETECT	(1U << 3)
#define I2C_COMD_DONE		(1U << 31)
#define I2C_SR_RXFIFO_CNT_MASK	0x3F00U
#define I2C_SR_RXFIFO_CNT_SH	8U
#define I2C_DATA_RDATA_MASK	0xFFU

/* HP_SYS_CLKRST fields (SVD). */
#define CLKRST_SOC_CLK_CTRL2		0x1C
#define CLKRST_PERI_CLK_CTRL10		0x40
#define CLKRST_REG(off) \
	(*(volatile uint32_t *)(HP_SYS_CLKRST_BASE + (off)))

#define CLKRST_I2C0_APB_CLK_EN		(1U << 12)
#define CLKRST_I2C0_SRC_SEL		(1U << 0)
#define CLKRST_I2C0_CLK_EN		(1U << 1)
#define CLKRST_I2C0_DIV_NUM		0x000003FCU
#define CLKRST_I2C0_DIV_NUM_SH		2U
#define CLKRST_I2C0_DIV_NUMER		0x0003FC00U
#define CLKRST_I2C0_DIV_NUMER_SH	10U
#define CLKRST_I2C0_DIV_DENOM		0x03FC0000U
#define CLKRST_I2C0_DIV_DENOM_SH	18U

#define I2C0_SCL_SIG	68U
#define I2C0_SDA_SIG	69U

#define I2C_SRC_HZ	40000000U
#define I2C_BUS_HZ	100000U

static monitor i2c_mon = MON_NMON;
static bool i2c_ready;
static int i2c_err = I2C_ERR_NONE;

static volatile uint32_t *i2c_comd(unsigned int n)
{
	return (volatile uint32_t *)(I2C0_BASE + I2C_COMD_BASE + 4U * n);
}

static void i2c_wrf(uint32_t off, uint32_t mask, uint32_t shift, uint32_t val)
{
	uint32_t v = I2C0_REG(off);

	v = (v & ~mask) | ((val << shift) & mask);
	I2C0_REG(off) = v;
}

static uint32_t i2c_cmdval(uint32_t op, uint32_t nbytes, bool ack_check,
			   bool ack_val)
{
	return (op << 11) | ((ack_val ? 1U : 0U) << 10) | (0U << 9) |
	       ((ack_check ? 1U : 0U) << 8) | (nbytes & 0xFFU);
}

static void i2c_pad(uint8_t pin)
{
	/* GPIO function, input path and pull-up enabled, open-drain pad.
	 * The output signal is routed through the GPIO matrix afterwards. */
	gpio_init(pin, GPIO_MODE_INPUT | GPIO_CONF_PULLUP |
		  GPIO_CONF_OPENDRAIN);
}

static void i2c_set_bus_timing(uint32_t bus_hz)
{
	uint32_t clkm_div = I2C_SRC_HZ / (bus_hz * 1024U) + 1U;
	uint32_t sclk_freq = I2C_SRC_HZ / clkm_div;
	uint32_t half_cycle = sclk_freq / bus_hz / 2U;
	uint32_t scl_wait_high = (bus_hz >= 80000U) ? (half_cycle / 2U - 2U)
						   : (half_cycle / 4U);
	uint32_t scl_high = half_cycle - scl_wait_high;
	uint32_t sda_hold = half_cycle / 4U;
	uint32_t sda_sample = half_cycle / 2U;
	uint32_t tout = 34U - __builtin_clz(5U * half_cycle);

	i2c_wrf(CLKRST_PERI_CLK_CTRL10, CLKRST_I2C0_DIV_NUM,
		CLKRST_I2C0_DIV_NUM_SH, clkm_div - 1U);
	i2c_wrf(CLKRST_PERI_CLK_CTRL10, CLKRST_I2C0_DIV_NUMER,
		CLKRST_I2C0_DIV_NUMER_SH, 0U);
	i2c_wrf(CLKRST_PERI_CLK_CTRL10, CLKRST_I2C0_DIV_DENOM,
		CLKRST_I2C0_DIV_DENOM_SH, 0U);

	i2c_wrf(I2C_SCL_LOW_PERIOD, 0x1FFU, 0, half_cycle - 1U);
	i2c_wrf(I2C_SCL_HIGH_PERIOD, 0x1FFU, 0, scl_high);
	i2c_wrf(I2C_SCL_HIGH_PERIOD, 0xFE00U, 9, scl_wait_high);
	i2c_wrf(I2C_SDA_HOLD, 0x1FFU, 0, sda_hold - 1U);
	i2c_wrf(I2C_SDA_SAMPLE, 0x1FFU, 0, sda_sample - 1U);
	i2c_wrf(I2C_SCL_RSTART_SETUP, 0x1FFU, 0, half_cycle - 1U);
	i2c_wrf(I2C_SCL_STOP_SETUP, 0x1FFU, 0, half_cycle - 1U);
	i2c_wrf(I2C_SCL_START_HOLD, 0x1FFU, 0, half_cycle - 1U);
	i2c_wrf(I2C_SCL_STOP_HOLD, 0x1FFU, 0, half_cycle - 1U);

	i2c_wrf(I2C_TO, I2C_TO_VALUE_MASK, 0, tout);
	I2C0_REG(I2C_TO) |= I2C_TO_EN;
}

static void i2c_fifo_reset(void)
{
	I2C0_REG(I2C_FIFO_CONF) |= (I2C_FIFO_RX_RST | I2C_FIFO_TX_RST);
	I2C0_REG(I2C_FIFO_CONF) &= ~(I2C_FIFO_RX_RST | I2C_FIFO_TX_RST);
}

int i2c_init(void)
{
	uint32_t ctr;

	if (i2c_ready)
		return 0;

	if (MON_ISBAD(i2c_mon)) {
		i2c_mon = moncreate();
		if (MON_ISBAD(i2c_mon))
			return -1;
	}

	CLKRST_REG(CLKRST_SOC_CLK_CTRL2) |= CLKRST_I2C0_APB_CLK_EN;
	CLKRST_REG(CLKRST_PERI_CLK_CTRL10) &= ~CLKRST_I2C0_SRC_SEL;
	CLKRST_REG(CLKRST_PERI_CLK_CTRL10) |= CLKRST_I2C0_CLK_EN;

	i2c_pad(I2C_SDA);
	i2c_pad(I2C_SCL);
	gpio_matrix_out(I2C_SCL, I2C0_SCL_SIG, false, false);
	gpio_matrix_out(I2C_SDA, I2C0_SDA_SIG, false, false);
	gpio_matrix_in(I2C_SCL, I2C0_SCL_SIG, false);
	gpio_matrix_in(I2C_SDA, I2C0_SDA_SIG, false);

	ctr = I2C0_REG(I2C_CTR);
	ctr &= ~(I2C_CTR_FORCE_OUTS | I2C_CTR_RX_FULL_ACK |
		 I2C_CTR_TX_LSB_FIRST | I2C_CTR_RX_LSB_FIRST |
		 I2C_CTR_ARBITRATION_EN);
	ctr |= I2C_CTR_MS_MODE;
	I2C0_REG(I2C_CTR) = ctr;

	i2c_set_bus_timing(I2C_BUS_HZ);
	i2c_fifo_reset();
	I2C0_REG(I2C_CTR) |= I2C_CTR_CONF_UPGATE;

	i2c_ready = true;
	return 0;
}

int i2c_last_error(void)
{
	return i2c_err;
}

static int i2c_lock(void)
{
	if (i2c_init() < 0)
		return -1;

	return monlock(i2c_mon);
}

static void i2c_unlock(void)
{
	monunlock(i2c_mon);
}

int i2c_bus_lock(void)
{
	return i2c_lock();
}

void i2c_bus_unlock(void)
{
	i2c_unlock();
}

static bool i2c_run(const uint32_t *cmds, unsigned int n)
{
	unsigned int deadline;
	volatile uint32_t *last = i2c_comd(n - 1);
	unsigned int i;

	i2c_err = I2C_ERR_NONE;
	I2C0_REG(I2C_INT_CLR) = 0xFFFFFFFFUL;
	I2C0_REG(I2C_CTR) |= I2C_CTR_FSM_RST;
	for (i = 0; i < n; i++)
		*i2c_comd(i) = cmds[i];
	I2C0_REG(I2C_CTR) |= I2C_CTR_CONF_UPGATE;
	I2C0_REG(I2C_CTR) |= I2C_CTR_TRANS_START;

	set_timeout(&deadline, msec_to_ticks(I2C_TIMEOUT_MS));

	while (!is_timeout(deadline)) {
		uint32_t raw = I2C0_REG(I2C_INT_RAW);

		if (raw & I2C_INT_NACK) {
			i2c_err = I2C_ERR_NACK;
		} else if (raw & I2C_INT_TIME_OUT) {
			i2c_err = I2C_ERR_BUS_TIMEOUT;
		} else if (raw & I2C_INT_ARB_LOST) {
			i2c_err = I2C_ERR_ARBITRATION;
		} else if ((raw & (I2C_INT_END_DETECT |
				    I2C_INT_TRANS_COMPLETE)) ||
			   (*last & I2C_COMD_DONE)) {
			I2C0_REG(I2C_INT_CLR) = 0xFFFFFFFFUL;
			return true;
		} else {
			continue;
		}

		I2C0_REG(I2C_INT_CLR) = 0xFFFFFFFFUL;
		I2C0_REG(I2C_CTR) |= I2C_CTR_FSM_RST;
		i2c_fifo_reset();
		return false;
	}

	i2c_err = I2C_ERR_STUCK;
	I2C0_REG(I2C_INT_CLR) = 0xFFFFFFFFUL;
	I2C0_REG(I2C_CTR) |= I2C_CTR_FSM_RST;
	i2c_fifo_reset();
	return false;
}

static void i2c_tx_byte(uint8_t b)
{
	I2C0_REG(I2C_DATA) = b;
}

static bool i2c_rx_drain(uint8_t *data, size_t len)
{
	unsigned int deadline;
	size_t i = 0;

	set_timeout(&deadline, msec_to_ticks(I2C_TIMEOUT_MS));

	while (i < len && !is_timeout(deadline)) {
		if ((I2C0_REG(I2C_SR) & I2C_SR_RXFIFO_CNT_MASK) >>
		    I2C_SR_RXFIFO_CNT_SH)
			data[i++] = (uint8_t)(I2C0_REG(I2C_DATA) &
					      I2C_DATA_RDATA_MASK);
	}
	return i == len;
}

static bool i2c_probe_raw(uint8_t dev)
{
	uint32_t cmds[4];

	i2c_fifo_reset();
	cmds[0] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 0U));
	cmds[1] = i2c_cmdval(I2C_OP_WRITE, 1, true, false);
	cmds[2] = i2c_cmdval(I2C_OP_STOP, 0, false, false);
	cmds[3] = i2c_cmdval(I2C_OP_END, 0, false, false);
	return i2c_run(cmds, 4);
}

static bool i2c_write_raw(uint8_t dev, const uint8_t *data, size_t len)
{
	uint32_t cmds[4];
	size_t i;

	if (!data || !len || len > 31)
		return false;

	i2c_fifo_reset();
	cmds[0] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 0U));
	for (i = 0; i < len; i++)
		i2c_tx_byte(data[i]);
	cmds[1] = i2c_cmdval(I2C_OP_WRITE, (uint32_t)(len + 1), true, false);
	cmds[2] = i2c_cmdval(I2C_OP_STOP, 0, false, false);
	cmds[3] = i2c_cmdval(I2C_OP_END, 0, false, false);
	return i2c_run(cmds, 4);
}

static bool i2c_read_raw(uint8_t dev, uint8_t *data, size_t len)
{
	uint32_t cmds[6];
	unsigned int n = 0;

	if (!data || !len || len > 32)
		return false;

	i2c_fifo_reset();
	cmds[n++] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 1U));
	cmds[n++] = i2c_cmdval(I2C_OP_WRITE, 1, true, false);
	if (len > 1)
		cmds[n++] = i2c_cmdval(I2C_OP_READ, (uint32_t)(len - 1),
				       false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_READ, 1, false, true);
	cmds[n++] = i2c_cmdval(I2C_OP_STOP, 0, false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_END, 0, false, false);
	if (!i2c_run(cmds, n))
		return false;
	return i2c_rx_drain(data, len);
}

static bool i2c_write_reg8_raw(uint8_t dev, uint8_t reg, uint8_t val)
{
	uint8_t buf[2] = { reg, val };

	return i2c_write_raw(dev, buf, 2);
}

static bool i2c_write_reg16_raw(uint8_t dev, uint16_t reg, uint8_t val)
{
	uint8_t buf[3] = { (uint8_t)(reg >> 8), (uint8_t)reg, val };

	return i2c_write_raw(dev, buf, 3);
}

static bool i2c_read_regs_raw(uint8_t dev, uint8_t reg, uint8_t *buf,
			      size_t len)
{
	uint32_t cmds[8];
	unsigned int n = 0;

	if (!buf || !len || len > 32)
		return false;

	i2c_fifo_reset();
	cmds[n++] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 0U));
	i2c_tx_byte(reg);
	cmds[n++] = i2c_cmdval(I2C_OP_WRITE, 2, true, false);
	cmds[n++] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 1U));
	cmds[n++] = i2c_cmdval(I2C_OP_WRITE, 1, true, false);
	if (len > 1)
		cmds[n++] = i2c_cmdval(I2C_OP_READ, (uint32_t)(len - 1),
				       false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_READ, 1, false, true);
	cmds[n++] = i2c_cmdval(I2C_OP_STOP, 0, false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_END, 0, false, false);
	if (n > 8)
		return false;
	if (!i2c_run(cmds, n))
		return false;
	return i2c_rx_drain(buf, len);
}

static bool i2c_read_regs16_raw(uint8_t dev, uint16_t reg, uint8_t *buf,
				size_t len)
{
	uint32_t cmds[8];
	unsigned int n = 0;

	if (!buf || !len || len > 32)
		return false;

	i2c_fifo_reset();
	cmds[n++] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 0U));
	i2c_tx_byte((uint8_t)(reg >> 8));
	i2c_tx_byte((uint8_t)reg);
	cmds[n++] = i2c_cmdval(I2C_OP_WRITE, 3, true, false);
	cmds[n++] = i2c_cmdval(I2C_OP_RSTART, 0, false, false);
	i2c_tx_byte((uint8_t)((dev << 1) | 1U));
	cmds[n++] = i2c_cmdval(I2C_OP_WRITE, 1, true, false);
	if (len > 1)
		cmds[n++] = i2c_cmdval(I2C_OP_READ, (uint32_t)(len - 1),
				       false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_READ, 1, false, true);
	cmds[n++] = i2c_cmdval(I2C_OP_STOP, 0, false, false);
	cmds[n++] = i2c_cmdval(I2C_OP_END, 0, false, false);
	if (n > 8)
		return false;
	if (!i2c_run(cmds, n))
		return false;
	return i2c_rx_drain(buf, len);
}

#define I2C_LOCKED(call) \
	do { \
		if (i2c_lock() < 0) \
			return false; \
		bool __ok = (call); \
		i2c_unlock(); \
		return __ok; \
	} while (0)

bool i2c_probe(uint8_t dev)
{
	I2C_LOCKED(i2c_probe_raw(dev));
}

bool i2c_write(uint8_t dev, const uint8_t *data, size_t len)
{
	I2C_LOCKED(i2c_write_raw(dev, data, len));
}

bool i2c_read(uint8_t dev, uint8_t *data, size_t len)
{
	I2C_LOCKED(i2c_read_raw(dev, data, len));
}

bool i2c_write_reg8(uint8_t dev, uint8_t reg, uint8_t val)
{
	I2C_LOCKED(i2c_write_reg8_raw(dev, reg, val));
}

bool i2c_write_reg16(uint8_t dev, uint16_t reg, uint8_t val)
{
	I2C_LOCKED(i2c_write_reg16_raw(dev, reg, val));
}

bool i2c_read_regs(uint8_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
	I2C_LOCKED(i2c_read_regs_raw(dev, reg, buf, len));
}

bool i2c_read_regs16(uint8_t dev, uint16_t reg, uint8_t *buf, size_t len)
{
	I2C_LOCKED(i2c_read_regs16_raw(dev, reg, buf, len));
}
