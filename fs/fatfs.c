/*
 * YaOS VFS adapter for the Xinu FAT file library (fl_*).
 *
 * VFS layer talks to fat_filelib.h (high-level file/dir API).
 * disk.c below fat_filelib provides sd_readsector/sd_writesector.
 */

#include <fs/fs.h>
#include <kernel/page.h>
#include <kernel/lock.h>
#include <error.h>
#include <string.h>
#include <stdlib.h>

#include "fat_filelib.h"
#include "fatfs.h"
#include <drivers/fat.h>

struct fatfs_node {
	struct inode inode;
	char path[FILENAME_MAX];
	struct links list;
};

static DEFINE_LINKS_HEAD(fat_nodes);
static DEFINE_MUTEX(fat_nodes_lock);

static struct fatfs_node *fatfs_node_find(struct superblock *sb, const char *path)
{
	struct links *curr;

	for (curr = fat_nodes.next; curr != &fat_nodes; curr = curr->next) {
		struct fatfs_node *n = get_container_of(curr, struct fatfs_node, list);
		if (n->inode.sb == sb && !strcmp(n->path, path))
			return n;
	}
	return NULL;
}

static struct fatfs_node *fatfs_node_get(struct superblock *sb, const char *path)
{
	struct fatfs_node *n;

	mutex_lock(&fat_nodes_lock);
	n = fatfs_node_find(sb, path);
	mutex_unlock(&fat_nodes_lock);
	if (n)
		return n;

	n = kmalloc(sizeof(struct fatfs_node));
	if (!n)
		return NULL;
	memset(n, 0, sizeof(*n));
	strncpy(n->path, path, FILENAME_MAX - 1);
	n->path[FILENAME_MAX - 1] = '\0';
	n->inode.addr = (unsigned int)n;
	n->inode.sb = sb;
	n->inode.refcount = 0;
	mutex_init(&n->inode.lock);
	links_init(&n->inode.list);
	links_init(&n->list);

	mutex_lock(&fat_nodes_lock);
	{
		struct fatfs_node *dup = fatfs_node_find(sb, path);
		if (dup) {
			mutex_unlock(&fat_nodes_lock);
			kfree(n);
			return dup;
		}
		links_add(&n->list, &fat_nodes);
	}
	mutex_unlock(&fat_nodes_lock);
	return n;
}

static void fat_read_inode(struct inode *inode);
static int fat_mount(struct device *dev);

static struct super_operations fat_super_ops = {
	.read_inode = fat_read_inode,
	.mount = fat_mount,
};

/* --- file operations --- */

struct fat_file {
	FL_FILE *fp;
};

struct fat_dir {
	FL_DIR dir;
	int opened;
};

static int fat_open(struct inode *inode, struct file *file)
{
	struct fatfs_node *n = (struct fatfs_node *)inode->addr;
	const char *path = n ? n->path : "/";

	if (inode->mode & FT_DIR) {
		struct fat_dir *d = kmalloc(sizeof(struct fat_dir));
		if (!d)
			return -ENOMEM;
		memset(d, 0, sizeof(*d));
		if (!fl_opendir(path, &d->dir)) {
			kfree(d);
			return -ENOENT;
		}
		d->opened = 1;
		file->offset = 0;
		file->option = d;
		return 0;
	}

	{
		const char *mode;
		struct fat_file *ff;
		int flags = file->flags;
		int wr = (flags & O_WRONLY) || ((flags & O_RDWR) == O_RDWR);
		int rdwr = ((flags & O_RDWR) == O_RDWR);
		int creat = (flags & O_CREATE);
		int trunc = (flags & O_TRUNC);
		int append = (flags & O_APPEND);

		if (append)
			mode = rdwr ? "a+" : "a";
		else if (trunc)
			mode = rdwr ? "w+" : "w";
		else if (rdwr)
			mode = creat ? "w+" : "r+";
		else if (wr)
			mode = creat ? "w" : "r+";
		else
			mode = "r";

		ff = kmalloc(sizeof(struct fat_file));
		if (!ff)
			return -ENOMEM;
		ff->fp = (FL_FILE *)fl_fopen(path, mode);
		if (!ff->fp && creat)
			ff->fp = (FL_FILE *)fl_fopen(path, rdwr ? "w+" : "w");
		if (!ff->fp) {
			kfree(ff);
			return -ENOENT;
		}
		file->offset = (append && ff->fp) ? (unsigned int)fl_ftell(ff->fp) : 0;
		file->option = ff;
		return 0;
	}
}

static size_t fat_read(struct file *file, void *buf, size_t len)
{
	struct fat_file *ff = file->option;
	int n;

	if (!file->inode || (file->inode->mode & FT_DIR))
		return 0;
	if (!ff || !ff->fp)
		return 0;
	n = fl_fread(buf, 1, (int)len, ff->fp);
	if (n < 0)
		n = 0;
	file->offset = (unsigned int)fl_ftell(ff->fp);
	return (size_t)n;
}

static size_t fat_write(struct file *file, void *buf, size_t len)
{
	struct fat_file *ff = file->option;
	struct fatfs_node *nnode = (struct fatfs_node *)file->inode->addr;
	int n;

	if (!file->inode || (file->inode->mode & FT_DIR))
		return 0;
	if (!ff || !ff->fp)
		return 0;
	if (file->flags & O_APPEND)
		fl_fseek(ff->fp, 0, SEEK_END);
	n = fl_fwrite(buf, 1, (int)len, ff->fp);
	if (n < 0)
		n = 0;
	file->offset = (unsigned int)fl_ftell(ff->fp);
	if (nnode && file->offset > nnode->inode.size)
		nnode->inode.size = file->offset;
	if (file->inode && file->offset > file->inode->size)
		file->inode->size = file->offset;
	return (size_t)n;
}

static int fat_readdir(struct file *file, struct vfs_dirent *ent)
{
	struct fat_dir *d = file->option;
	fl_dirent fe;

	if (!file->inode || !(file->inode->mode & FT_DIR) || !d || !d->opened)
		return -EINVAL;
	if (fl_readdir(&d->dir, &fe) != 0)
		return 0; /* end */

	memset(ent, 0, sizeof(*ent));
	strncpy(ent->name, fe.filename, FILENAME_MAX - 1);
	ent->name[FILENAME_MAX - 1] = '\0';
	ent->type = fe.is_dir ? FT_DIR : FT_FILE;
	ent->size = fe.size;
	ent->inode = fe.cluster ? fe.cluster : 1;
	return 1;
}

static int fat_close(struct file *file)
{
	if (file->inode && (file->inode->mode & FT_DIR)) {
		struct fat_dir *d = file->option;
		if (d) {
			if (d->opened)
				fl_closedir(&d->dir);
			kfree(d);
			file->option = NULL;
		}
		return 0;
	}

	{
		struct fat_file *ff = file->option;
		if (ff) {
			if (ff->fp)
				fl_fclose(ff->fp);
			kfree(ff);
			file->option = NULL;
		}
	}
	return 0;
}

static int fat_seek(struct file *file, unsigned int offset, int whence)
{
	struct fat_file *ff = file->option;
	int origin;

	if (!file->inode || (file->inode->mode & FT_DIR))
		return -EINVAL;
	if (!ff || !ff->fp)
		return -EFAULT;
	switch (whence) {
	case SEEK_SET: origin = SEEK_SET; break;
	case SEEK_CUR: origin = SEEK_CUR; break;
	case SEEK_END: origin = SEEK_END; break;
	default: return -EINVAL;
	}
	if (fl_fseek(ff->fp, (long)offset, origin) < 0)
		return -EFAULT;
	file->offset = (unsigned int)fl_ftell(ff->fp);
	return 0;
}

static int fat_ioctl(struct file *file, int request, void *data)
{
	(void)file; (void)request; (void)data;
	return -EINVAL;
}

static struct file_operations fat_fops = {
	.open    = fat_open,
	.read    = fat_read,
	.write   = fat_write,
	.close   = fat_close,
	.seek    = fat_seek,
	.ioctl   = fat_ioctl,
	.readdir = fat_readdir,
};

/* --- inode operations --- */

static int fat_lookup(struct inode *inode, const char *pathname);
static int fat_create(struct inode *inode, const char *pathname, int mode);
static int fat_delete(struct inode *inode, const char *pathname);
static int fat_mkdir(struct inode *inode, const char *pathname, int mode);
static int fat_rmdir(struct inode *inode, const char *pathname);

static struct inode_operations fat_iops = {
	.lookup = fat_lookup,
	.create = fat_create,
	.delete = fat_delete,
	.mkdir  = fat_mkdir,
	.rmdir  = fat_rmdir,
};

static int fat_lookup(struct inode *inode, const char *pathname)
{
	struct fatfs_node *n;
	const char *path = pathname;
	FL_FILE *fp;

	if (!path || !*path)
		path = "/";

	n = fatfs_node_get(inode->sb, path);
	if (!n)
		return -ENOMEM;

	fp = (FL_FILE *)fl_fopen(path, "r");
	if (fp) {
		fl_fseek(fp, 0, SEEK_END);
		n->inode.size = (size_t)fl_ftell(fp);
		fl_fclose(fp);
		n->inode.mode = FT_FILE;
		n->inode.iop = &fat_iops;
		n->inode.fop = &fat_fops;
		inode->addr = (unsigned int)n;
		inode->mode = n->inode.mode;
		inode->size = n->inode.size;
		inode->iop = n->inode.iop;
		inode->fop = n->inode.fop;
		return 0;
	}

	/* try as dir */
	{
		FL_DIR d;
		if (fl_opendir(path, &d)) {
			fl_closedir(&d);
			n->inode.mode = FT_DIR;
			n->inode.size = 0;
			n->inode.iop = &fat_iops;
			n->inode.fop = &fat_fops;
			inode->addr = (unsigned int)n;
			inode->mode = n->inode.mode;
			inode->size = n->inode.size;
			inode->iop = n->inode.iop;
			inode->fop = n->inode.fop;
			return 0;
		}
	}

	/* fallback: root always exists */
	if (path[0] == '/' && path[1] == '\0') {
		n->inode.mode = FT_DIR;
		n->inode.size = 0;
		n->inode.iop = &fat_iops;
		n->inode.fop = &fat_fops;
		inode->addr = (unsigned int)n;
		inode->mode = n->inode.mode;
		inode->size = n->inode.size;
		inode->iop = n->inode.iop;
		inode->fop = n->inode.fop;
		return 0;
	}

	return -ENOENT;
}

static int fat_create(struct inode *inode, const char *pathname, int mode)
{
	(void)inode;
	if (GET_FILE_TYPE(mode) == FT_DIR) {
		if (fl_createdirectory(pathname))
			return 0;
		return -EIO;
	}
	{
		FL_FILE *fp = (FL_FILE *)fl_fopen(pathname, "w");
		if (!fp)
			return -EIO;
		fl_fclose(fp);
	}
	return 0;
}

static int fat_delete(struct inode *inode, const char *pathname)
{
	struct fatfs_node *n;
	(void)inode;
	if (fl_remove(pathname) == 0) {
		mutex_lock(&fat_nodes_lock);
		n = fatfs_node_find(inode ? inode->sb : NULL, pathname);
		if (n) { links_del(&n->list); mutex_unlock(&fat_nodes_lock); kfree(n); }
		else mutex_unlock(&fat_nodes_lock);
		return 0;
	}
	return -EIO;
}

static int fat_mkdir(struct inode *inode, const char *pathname, int mode)
{
	(void)inode; (void)mode;
	return fl_createdirectory(pathname) ? 0 : -EIO;
}

static int fat_rmdir(struct inode *inode, const char *pathname)
{
	struct fatfs_node *n;
	(void)inode;
	if (fl_removedirectory(pathname) == 0) {
		mutex_lock(&fat_nodes_lock);
		n = fatfs_node_find(inode ? inode->sb : NULL, pathname);
		if (n) { links_del(&n->list); mutex_unlock(&fat_nodes_lock); kfree(n); }
		else mutex_unlock(&fat_nodes_lock);
		return 0;
	}
	return -EIO;
}

static void fat_read_inode(struct inode *inode)
{
	struct fatfs_node *n = (struct fatfs_node *)inode->addr;
	if (n) {
		inode->mode = n->inode.mode;
		inode->size = n->inode.size;
	}
	inode->iop = &fat_iops;
	inode->fop = &fat_fops;
}

static int fat_mount(struct device *dev)
{
	(void)dev;
	return fatMounted() ? 0 : -ENODEV;
}

static int fat_read_super(struct superblock *sb, struct device *dev)
{
	struct fatfs_node *root;

	(void)dev;
	if (!fatMounted())
		return -ENODEV;

	root = fatfs_node_get(sb, "/");
	if (!root)
		return -ENOMEM;
	root->inode.mode = FT_DIR;
	root->inode.size = 0;
	root->inode.iop = &fat_iops;
	root->inode.fop = &fat_fops;
	sb->root_inode = (unsigned int)root;
	sb->op = &fat_super_ops;
	return 0;
}

void fatfs_register(void)
{
	struct file_system_type *fs;

	fs = kmalloc(sizeof(struct file_system_type));
	if (!fs)
		return;
	fs->read_super = fat_read_super;
	fs->next = NULL;
	add_file_system(fs, "fat");
}
