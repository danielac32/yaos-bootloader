/*
 * AXP2101 PMIC on the shared I2C0 bus (address 0x34).
 *
 * Ported from Xinu device/power to the YaOS I2C API.  The driver is
 * read-only except for the two documented soft controls (power off and SoC
 * reset).  Everything else on the PMIC may cut the 3V3 rail, so do not add
 * raw writes here without a very good reason.
 */

#ifndef __DRIVERS_POWER_H__
#define __DRIVERS_POWER_H__

#include <stdbool.h>
#include <stdint.h>

/* Power supply and battery state, read in one pass. */
typedef struct {
	uint8_t percent;	/* 0xA4: battery state of charge, 0..100 */
	uint16_t vbat_mv;	/* ADC channel 0: 1 mV per LSB */
	bool vbus_good;		/* 0x00[5]: VBUS input is valid */
	bool battery;		/* 0x00[3]: battery is connected */
	bool system_on;		/* 0x01[4]: system is on */
	uint8_t charge;		/* 0x01[2:0], see POWER_CHG_* */
	uint8_t current;	/* 0x01[6:5], see POWER_CUR_* */
} power_info_t;

/* Bits 2:0 of 0x01 (PMU status2): charger state. */
#define POWER_CHG_TRICKLE	0	/* 000: reduced pre-charge */
#define POWER_CHG_FAST		2	/* 010: constant current */
#define POWER_CHG_ABSORB	3	/* 011: constant voltage */
#define POWER_CHG_DONE		4	/* 100: charge complete */
#define POWER_CHG_NONE		5	/* 101: not charging */

/* Bits 6:5 of 0x01: battery current direction. */
#define POWER_CUR_STANDBY	0
#define POWER_CUR_CHARGE	1
#define POWER_CUR_DISCHARGE	2

/* Probe and identify the PMIC (ChipID 0x03 == 0x4A). */
bool power_init(void);
bool power_present(void);

/* Battery charge in percent, or -1 when the PMIC is not available. */
int power_percent(void);

/* Full snapshot; false if any read fails. */
bool power_info(power_info_t *info);

/* Software power-off / SoC reset through 0x10.  These normally do not
 * return because the PMIC removes the rail or resets the SoC. */
bool power_shutdown(void);
bool power_reset(void);

/* /dev/power0 ioctl requests. */
#define POWER_CTRL_INFO		0x01	/* data = power_info_t * */
#define POWER_CTRL_PERCENT	0x02	/* returns 0..100 or -1 */
#define POWER_CTRL_SHUTDOWN	0x03
#define POWER_CTRL_RESET	0x04

#endif /* __DRIVERS_POWER_H__ */
