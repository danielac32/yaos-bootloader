/*
 * Capacitive touch controller on the shared I2C0 bus.
 *
 * Ported from Xinu device/touch: the FT6336 exposes the FT5x06-compatible
 * report block (TD_STATUS at 0x02, five six-byte point records from 0x03).
 * The panel is polled; TP_INT is not used.
 */

#ifndef __DRIVERS_TOUCH_H__
#define __DRIVERS_TOUCH_H__

#include <stdbool.h>
#include <stdint.h>

typedef enum {
	TOUCH_NONE = 0,
	TOUCH_FT6336,
} touch_type_t;

/* One reported point, in panel pixels (0..319 x 0..479). */
typedef struct {
	uint16_t x;
	uint16_t y;
	uint8_t id;
} touch_point_t;

#define TOUCH_MAX_POINTS	5

/* Release TP_RST and probe for a controller. */
bool touch_init(void);
bool touch_present(void);
touch_type_t touch_type(void);

/* Read up to cap points; returns how many are reported (0 = no finger). */
int touch_read(touch_point_t *pts, int cap);

/* /dev/touch0 ioctl requests.  read(fd, pts, cap) returns the point count. */
#define TOUCH_CTRL_REINIT	0x01	/* reset and probe the controller */
#define TOUCH_CTRL_TYPE		0x02	/* returns touch_type_t */

#endif /* __DRIVERS_TOUCH_H__ */
