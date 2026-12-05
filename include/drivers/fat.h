#ifndef _DRIVERS_FAT_H_
#define _DRIVERS_FAT_H_

#include <stdbool.h>
#include <stdint.h>
#include <drivers/sdblock.h>

/* Volume name written into the boot sector when the caller gives none. */
#define FAT_DEFAULT_LABEL   "YAOS"

/* control(FAT0, CMD, arg1, arg2) */
#define FAT_CTRL_MOUNTED  0x01 /* arg1 ignored; returns 1 if mounted     */
#define FAT_CTRL_BLOCKS   0x02 /* arg1 ignored; returns capacity in 512B */
#define FAT_CTRL_FORMAT   0x03 /* arg1 is a const char * label; erases
                                * the volume and mounts the fresh one      */

int fatInit(void);
int fatControl(int func, long arg1, long arg2);

bool fatMounted(void);
int fatFormat(const char *label);

void fatLibLock(void);
void fatLibUnlock(void);

#endif /* _DRIVERS_FAT_H_ */
