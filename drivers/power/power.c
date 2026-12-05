/*
 * AXP2101 PMIC on the shared I2C0 bus.
 *
 * Ported from Xinu device/power/power.c.  Access is serialized by the I2C
 * driver's reentrant monitor; a multi-register snapshot holds it across the
 * whole sequence so the values belong to the same sample.
 */

#include <board.h>
#include <drivers/i2c.h>
#include <drivers/power.h>
#include <stddef.h>

/* PMIC registers used by this driver. */
#define AXP_REG_COMMON_CONFIG	0x10	/* RWAC: bit0 PWROFF, bit1 reset */
#define AXP_COMMON_SOFT_PWROFF	0x01
#define AXP_COMMON_SOFT_RESET	0x02

#define AXP_REG_STATUS1		0x00	/* RO: VBUS, BATFET, battery */
#define AXP_REG_STATUS2		0x01	/* RO: charger and current */
#define AXP_REG_CHIPID		0x03	/* RO: 0x4A on AXP2101 */
#define AXP_REG_VBAT_H		0x34	/* vbat[13:8] in bits 5:0 */
#define AXP_REG_VBAT_L		0x35	/* vbat[7:0] */
#define AXP_REG_SOC		0xA4	/* RO: battery percentage */

#define AXP_CHIPID_VALUE	0x4A
#define AXP_SOC_MAX		100U

static bool pmic;

static bool axp_read(uint8_t reg, uint8_t *buf, size_t len)
{
	return i2c_read_regs(AXP2101_ADDR, reg, buf, len);
}

bool power_init(void)
{
	uint8_t id = 0;

	pmic = false;

	if (!i2c_probe(AXP2101_ADDR))
		return false;

	if (!axp_read(AXP_REG_CHIPID, &id, 1) || id != AXP_CHIPID_VALUE)
		return false;

	pmic = true;
	return true;
}

bool power_present(void)
{
	return pmic;
}

bool power_shutdown(void)
{
	uint8_t cfg;
	bool ok;

	if (!pmic)
		return false;

	if (i2c_bus_lock() < 0)
		return false;

	ok = axp_read(AXP_REG_COMMON_CONFIG, &cfg, 1);
	if (ok) {
		cfg |= AXP_COMMON_SOFT_PWROFF;
		ok = i2c_write_reg8(AXP2101_ADDR, AXP_REG_COMMON_CONFIG, cfg);
	}

	i2c_bus_unlock();
	return ok;
}

bool power_reset(void)
{
	uint8_t cfg;
	bool ok;

	if (!pmic)
		return false;

	if (i2c_bus_lock() < 0)
		return false;

	ok = axp_read(AXP_REG_COMMON_CONFIG, &cfg, 1);
	if (ok) {
		cfg |= AXP_COMMON_SOFT_RESET;
		ok = i2c_write_reg8(AXP2101_ADDR, AXP_REG_COMMON_CONFIG, cfg);
	}

	i2c_bus_unlock();
	return ok;
}

int power_percent(void)
{
	uint8_t soc;

	if (!pmic || !axp_read(AXP_REG_SOC, &soc, 1))
		return -1;

	return (soc > AXP_SOC_MAX) ? (int)AXP_SOC_MAX : (int)soc;
}

bool power_info(power_info_t *info)
{
	uint8_t status[2];
	uint8_t adc[2];
	uint8_t soc;
	bool ok;

	if (info == NULL || !pmic)
		return false;

	if (i2c_bus_lock() < 0)
		return false;

	ok = axp_read(AXP_REG_STATUS1, status, sizeof(status)) &&
	     axp_read(AXP_REG_VBAT_H, adc, sizeof(adc)) &&
	     axp_read(AXP_REG_SOC, &soc, 1);

	i2c_bus_unlock();

	if (!ok)
		return false;

	/* The ADC is 14 bits; the top two bits of 0x34 are channel debug. */
	info->vbat_mv = (uint16_t)((((uint16_t)(adc[0] & 0x3FU)) << 8) |
				  adc[1]);
	info->percent = (soc > AXP_SOC_MAX) ? AXP_SOC_MAX : soc;
	info->vbus_good = (status[0] & 0x20U) != 0;
	info->battery = (status[0] & 0x08U) != 0;
	info->system_on = (status[1] & 0x10U) != 0;
	info->charge = status[1] & 0x07U;
	info->current = (uint8_t)((status[1] >> 5) & 0x03U);

	return true;
}
