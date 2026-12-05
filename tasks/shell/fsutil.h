/*
 * Helpers shared by the FAT shell commands.
 *
 * The shell talks to the Xinu FAT library (fat_filelib) directly; there is no
 * VFS and no file descriptor in this path.
 */

#ifndef __SHELL_FSUTIL_H__
#define __SHELL_FSUTIL_H__

#include <types.h>
#include <stdbool.h>
#include <stddef.h>

#ifndef TRUE
#define TRUE	1
#define FALSE	0
#endif
#ifndef OK
#define OK	0
#define SYSERR	(-1)
#endif

#define FS_PATH_MAX	128

extern char fs_cwd[FS_PATH_MAX];

bool fs_mounted(void);
bool fs_exists(const char *path);
bool fs_resolve(const char *arg, char *out, size_t outsz);
int fs_copy(const char *src, const char *dst);
const char *fs_basename(const char *path);
int fs_copy_tree(const char *src, const char *dst);
int fs_remove_tree(const char *path);

#endif /* __SHELL_FSUTIL_H__ */
