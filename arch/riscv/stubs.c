#include <kernel/init.h>
#include <kernel/lock.h>
#include <kernel/device.h>
#include <kernel/page.h>
#include <types.h>
#include <io.h>
#include <stddef.h>
#include <stdarg.h>
#include <fs/fs.h>
#include <error.h>
#include <string.h>
#include <kernel/syscall.h>
#include <kernel/power.h>
struct ktimer;
int sys_timer_create(struct ktimer *new);
#undef read
#undef write
#undef open
#undef close
#undef seek
#undef ioctl

/* Stubs for symbols from excluded kernel/device.c, syscall.c, etc. */

void __lock_atomic(lock_t *counter)
{
	while (1) {
		int v = UNLOCKED;
		if (__atomic_compare_exchange_n(counter, &v, 0, 0,
				__ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
			break;
	}
	__asm__ __volatile__("fence rw, rw" ::: "memory");
}

void __unlock_atomic(lock_t *counter)
{
	__atomic_store_n(counter, UNLOCKED, __ATOMIC_RELEASE);
	__asm__ __volatile__("fence rw, rw" ::: "memory");
}

/* kernel/buffer.c is excluded from this bring-up build. */
void __sync(struct device *dev) { (void)dev; }

#define MAX_ISR 128
static void (*isr_table[MAX_ISR])(int);
static volatile int active_irq = -1;

int register_isr(int lvector, void (*handler)(int))
{
	if (lvector >= 0 && lvector < MAX_ISR)
		isr_table[lvector] = handler;
	return 0;
}

void (*get_isr(int lvector))(int)
{
	if (lvector >= 0 && lvector < MAX_ISR)
		return isr_table[lvector];
	return 0;
}

int __get_active_irq(void) { return active_irq; }
int __in_interrupt(void) { return active_irq >= 0; }

#undef in_interrupt
int in_interrupt(void) { return active_irq >= 0; }

/*
 * Called from the trap handler for every non-timer machine interrupt.
 * `cause` still contains the CLIC-encoded mcause; the low 12 bits hold the
 * CLIC line number, which is also our ISR table index.
 */
void irq_dispatch(unsigned int cause)
{
	int irq = (int)(cause & 0xfffU);
	void (*handler)(int);

	if (irq < 0 || irq >= MAX_ISR)
		return;

	handler = isr_table[irq];
	active_irq = irq;
	if (handler)
		handler(irq);
	active_irq = -1;
}

int sys_read(int fd, void *buf, size_t len)
{
	struct file *file = getfile(fd);

	if (!file || !buf || !file->op || !file->op->read)
		return -1;

	return file->op->read(file, buf, len);
}

int sys_write(int fd, void *buf, size_t len)
{
	struct file *file = getfile(fd);

	if (!file || !buf || !file->op || !file->op->write)
		return -1;

	return file->op->write(file, buf, len);
}

int sys_ioctl(int fd, int request, void *data)
{
	struct file *file = getfile(fd);

	if (!file || !file->op || !file->op->ioctl)
		return -EFAULT;

	return file->op->ioctl(file, request, data);
}

unsigned int __get_usp(void) { unsigned int v; __asm__ __volatile__("mv %0, sp" : "=r"(v)); return v; }
unsigned int __get_sp(void)  { unsigned int v; __asm__ __volatile__("mv %0, sp" : "=r"(v)); return v; }

/*
 * `syscall` lives in arch/riscv/startup.S.  It must be a hand-written
 * `ecall; ret` stub: a variadic C function makes GCC spill a1..a7 into the
 * caller's stack frame (sp+4..sp+28) before the ecall, corrupting the
 * caller's locals (this broke write() character data).
 */

int syscall_dispatch(long n, long a1, long a2, long a3, long a4)
{
	switch (n) {
	case SYSCALL_RESERVED:
		return 0;
	case SYSCALL_SCHEDULE:
		/* schedule()/yield() are direct calls in the kernel; invoking
		 * the scheduler from inside the trap frame would nest contexts.
		 * Report success and let the next interrupt preempt. */
		return 0;
	case SYSCALL_TEST:
		return (int)(a1 + a2 + a3);
	case SYSCALL_OPEN:
		return sys_open((char *)a1, (int)a2, (void *)a3);
	case SYSCALL_READ:
		return sys_read((int)a1, (void *)a2, (size_t)a3);
	case SYSCALL_WRITE:
		return sys_write((int)a1, (void *)a2, (size_t)a3);
	case SYSCALL_CLOSE:
		return sys_close((int)a1);
	case SYSCALL_SEEK:
		return sys_seek((int)a1, (unsigned int)a2, (int)a3);
	case SYSCALL_IOCTL:
		return sys_ioctl((int)a1, (int)a2, (void *)a3);
	case SYSCALL_MKNOD:
		return sys_mknod((const char *)a1, (unsigned int)a2, (dev_t)a3);
	case SYSCALL_YIELD:
		return 0;
	case SYSCALL_KILL:
		/* No task teardown yet; the old stub was a no-op too. */
		return 0;
	case SYSCALL_REMOVE:
		return sys_remove((const char *)a1);
	case SYSCALL_MKDIR:
		return sys_mkdir((const char *)a1, (int)a2);
	case SYSCALL_RMDIR:
		return sys_rmdir((const char *)a1);
	case SYSCALL_STAT:
		return sys_stat((const char *)a1, (void *)a2);
	case SYSCALL_SHUTDOWN:
		return sys_shutdown((int)a1);
	case SYSCALL_TIMER_CREATE:
		return sys_timer_create((struct ktimer *)a1);
	default:
		return -1;
	}
}

#ifndef CONFIG_TIMER
int __del_timer_if_match(void *addr) { (void)addr; return 0; }
#endif


unsigned int __get_cntl(void) { return 0; }

/*
 * Real semaphore/mutex primitives on YaOS waitqueues.
 * counter >= 0 : available tokens; counter < 0 : waiters minus tokens.
 */
void __semaphore_dec(struct semaphore *sem, int ms)
{
	int ret;

	if (__atomic_sub_fetch(&sem->counter, 1, __ATOMIC_SEQ_CST) >= 0)
		return;

	ret = sleep_in_waitqueue(&sem->wq, ms);
	if (ret == -ETIME) {
		if (__atomic_add_fetch(&sem->counter, 1, __ATOMIC_SEQ_CST) <= 0)
			wq_wake(&sem->wq, 1);
	}
}

int __semaphore_dec_wait(struct semaphore *sem, int ms)
{
	int ret;

	if (__atomic_sub_fetch(&sem->counter, 1, __ATOMIC_SEQ_CST) >= 0)
		return 0;

	ret = sleep_in_waitqueue(&sem->wq, ms);
	if (ret == -ETIME) {
		if (__atomic_add_fetch(&sem->counter, 1, __ATOMIC_SEQ_CST) <= 0)
			wq_wake(&sem->wq, 1);
		return -ETIME;
	}
	return 0;
}

void __semaphore_inc(struct semaphore *sem)
{
	if (__atomic_add_fetch(&sem->counter, 1, __ATOMIC_SEQ_CST) <= 0)
		wq_wake(&sem->wq, 1);
}

#undef __ret
void __ret(void) { __asm__ __volatile__("ret"); }

int ffs(int x)
{
	int r = 1;
	if (!x) return 0;
	if (!(x & 0xffff)) { x >>= 16; r += 16; }
	if (!(x & 0x00ff)) { x >>= 8;  r += 8;  }
	if (!(x & 0x000f)) { x >>= 4;  r += 4;  }
	if (!(x & 0x0003)) { x >>= 2;  r += 2;  }
	if (!(x & 0x0001)) { r += 1; }
	return r;
}

int fls(int x)
{
	int r = 32;
	if (!x) return 0;
	if (!(x & 0xffff0000u)) { x <<= 16; r -= 16; }
	if (!(x & 0xff000000u)) { x <<= 8;  r -= 8;  }
	if (!(x & 0xf0000000u)) { x <<= 4;  r -= 4;  }
	if (!(x & 0xc0000000u)) { x <<= 2;  r -= 2;  }
	if (!(x & 0x80000000u)) { r -= 1; }
	return r;
}

char *itoa(int value, char *str, int base)
{
	char *p = str;
	char *p1, *p2;
	unsigned int uv;
	if (base == 10 && value < 0) { *p++ = '-'; uv = (unsigned int)(-value); }
	else uv = (unsigned int)value;
	p1 = p;
	do { int r = uv % base; *p++ = (r < 10) ? ('0'+r) : ('a'+r-10); uv /= base; } while (uv);
	*p = '\0';
	p2 = p - 1;
	while (p1 < p2) { char t = *p1; *p1 = *p2; *p2 = t; p1++; p2--; }
	return str;
}



/* --- VFS-aware stubs for shell/fs --- */
extern struct superblock *search_super(const char *pathname);
extern struct inode *iget(struct superblock *sb, unsigned int addr);
extern void ilink(struct inode *inode);
extern unsigned int mkfile(struct file *file);
extern void rmfile(struct file *file);

int sys_open_core(char *filename, int mode, void *option)
{
	struct superblock *sb;
	struct inode *inode, *new;
	struct file file;
	struct file_operations *ops;
	int err = -ENOENT;

	if ((sb = search_super(filename)) == NULL) goto out;
	if ((new = kmalloc(sizeof(struct inode))) == NULL) { err = -ENOMEM; goto out; }
	new->addr = sb->root_inode;
	new->sb = sb;
	mutex_init(&new->lock);
	sb->op->read_inode(new);
	if (new->iop == NULL) { err = -EAGAIN; goto out_free; }
	if ((ops = kmalloc(sizeof(struct file_operations))) == NULL) { err = -ENOMEM; goto out_free; }
	if (new->iop->lookup(new, filename + sb->pathname_len)) {
		if (!(mode & O_CREATE)) { err = -ENOENT; goto out_free_ops; }
		if (!new->iop->create || new->iop->create(new, filename + sb->pathname_len, FT_FILE)) {
			err = -EEXIST; goto out_free_ops;
		}

		/* re-read the root inode and look the new file up so the inode
		 * carries the real type/size instead of the root's. */
		new->addr = sb->root_inode;
		new->sb = sb;
		sb->op->read_inode(new);
		if (new->iop->lookup(new, filename + sb->pathname_len)) {
			err = -ENOENT; goto out_free_ops;
		}
	}
	if ((inode = iget(new->sb, new->addr)) == NULL) {
		ilink(new);
		inode = new;
		inode->refcount = 0;
		mutex_init(&inode->lock);
	} else {
		kfree(new);
	}
	mutex_lock(&inode->lock);
	inode->refcount++;
	mutex_unlock(&inode->lock);
	if (GET_FILE_TYPE(inode->mode) == FT_DEV)
		memcpy(ops, getdev(inode->dev)->op, sizeof(struct file_operations));
	else
		memcpy(ops, inode->fop, sizeof(struct file_operations));
	file.flags = mode; file.option = option; file.offset = 0; file.inode = inode; file.op = ops;
	if (file.op->open) {
		if ((err = file.op->open(inode, &file)) < 0) {
			mutex_lock(&inode->lock); inode->refcount--; mutex_unlock(&inode->lock);
			if (inode == new) goto out_free_ops;
			kfree(ops); goto out;
		}
	}
	return mkfile(&file);
out_free_ops: kfree(ops);
out_free: kfree(new);
out: return err;
}

int sys_open(char *filename, int mode, void *option)
{
	return sys_open_core(filename, mode, option);
}

int __open2(const char *filename, int mode) { return sys_open((char *)filename, mode, NULL); }
int open(const char *filename, int mode, ...) { return sys_open((char *)filename, mode, NULL); }

int sys_close(int fd)
{
	struct file *file = getfile(fd);
	if (!file) return -EFAULT;
	if (file->op && file->op->close) file->op->close(file);
	rmfile(file);
	return 0;
}
int close(int fd) { return sys_close(fd); }

int sys_seek(int fd, unsigned int offset, int whence)
{
	struct file *file = getfile(fd);
	if (!file || !file->op || !file->op->seek) return -EFAULT;
	return file->op->seek(file, offset, whence);
}

int ioctl(int fd, int request, ...)
{
	va_list ap;
	void *data;

	va_start(ap, request);
	data = va_arg(ap, void *);
	va_end(ap);

	return sys_ioctl(fd, request, data);
}

int sys_shutdown(int option)
{
	if (option == 2)
		reboot();
	return 0;
}
int shutdown(int option) { return sys_shutdown(option); }

/*
 * VFS remove/mkdir/rmdir/stat.
 * Paths arriving here are absolute VFS paths ("/sd/foo"); the inode
 * operations of the mounted filesystem expect the path relative to its
 * mount point ("/foo"), which is exactly what lookup() also receives.
 */
static const char *vfs_rel(struct superblock *sb, const char *pathname)
{
	const char *rel = pathname + sb->pathname_len;

	/* fat_filelib requires an absolute path ('/foo'), not a bare name. */
	return *rel ? rel : "/";
}

static struct inode *vfs_lookup_inode(const char *pathname, int *err)
{
	struct superblock *sb;
	struct inode *inode;

	*err = 0;
	if ((sb = search_super(pathname)) == NULL) {
		*err = -ENOENT;
		return NULL;
	}
	if ((inode = kmalloc(sizeof(*inode))) == NULL) {
		*err = -ENOMEM;
		return NULL;
	}
	inode->addr = sb->root_inode;
	inode->sb = sb;
	mutex_init(&inode->lock);
	sb->op->read_inode(inode);
	if (inode->iop == NULL) {
		*err = -EAGAIN;
		kfree(inode);
		return NULL;
	}
	if (inode->iop->lookup(inode, vfs_rel(sb, pathname))) {
		*err = -ENOENT;
		kfree(inode);
		return NULL;
	}
	return inode;
}

int sys_remove(const char *pathname)
{
	struct inode *inode, *found;
	int err;

	if ((inode = vfs_lookup_inode(pathname, &err)) == NULL)
		return err;

	found = iget(inode->sb, inode->addr);
	if (found == NULL) {
		inode->refcount = 0;
		found = inode;
	} else {
		kfree(inode);
	}

	if (!found->iop || !found->iop->delete)
		err = -ENOSYS;
	else
		err = found->iop->delete(found, vfs_rel(found->sb, pathname));

	if (!err && found != inode) {
		iunlink(found);
		kfree(found);
	}
	return err;
}

int sys_mkdir(const char *pathname, int mode)
{
	struct superblock *sb;
	struct inode *inode;
	int err;

	if ((sb = search_super(pathname)) == NULL)
		return -ENOENT;
	if ((inode = kmalloc(sizeof(*inode))) == NULL)
		return -ENOMEM;
	inode->addr = sb->root_inode;
	inode->sb = sb;
	mutex_init(&inode->lock);
	sb->op->read_inode(inode);
	if (!inode->iop) { err = -EAGAIN; goto out; }
	if (!inode->iop->lookup(inode, vfs_rel(sb, pathname))) { err = -EEXIST; goto out; }
	if (!inode->iop->mkdir) { err = -ENOSYS; goto out; }
	err = inode->iop->mkdir(inode, vfs_rel(sb, pathname), mode);
out:
	kfree(inode);
	return err;
}

int sys_rmdir(const char *pathname)
{
	struct superblock *sb;
	struct inode *inode;
	int err;

	if ((sb = search_super(pathname)) == NULL)
		return -ENOENT;
	if ((inode = kmalloc(sizeof(*inode))) == NULL)
		return -ENOMEM;
	inode->addr = sb->root_inode;
	inode->sb = sb;
	mutex_init(&inode->lock);
	sb->op->read_inode(inode);
	if (!inode->iop) { err = -EAGAIN; goto out; }
	if (inode->iop->lookup(inode, vfs_rel(sb, pathname))) { err = -ENOENT; goto out; }
	if (inode->iop->rmdir)
		err = inode->iop->rmdir(inode, vfs_rel(sb, pathname));
	else if (inode->iop->delete)
		err = inode->iop->delete(inode, vfs_rel(sb, pathname));
	else
		err = -ENOSYS;
out:
	kfree(inode);
	return err;
}

int sys_stat(const char *pathname, struct stat *st)
{
	struct inode *inode;
	int err;

	if (!st)
		return -EFAULT;
	if ((inode = vfs_lookup_inode(pathname, &err)) == NULL)
		return err;

	st->ino = inode->addr;
	st->mode = inode->mode;
	st->size = inode->size;
	st->dev = inode->dev;
	st->blksize = 512;
	kfree(inode);
	return 0;
}

long strtol(const char *nptr, char **endptr, int base)
{
    const char *p = nptr;
    long sign = 1, val = 0;
    while (*p == ' ' || *p == '\t' || *p == '\n') p++;
    if (*p == '-') { sign = -1; p++; }
    else if (*p == '+') p++;
    if (base == 0) {
        if (*p == '0' && (p[1] == 'x' || p[1] == 'X')) { base = 16; p += 2; }
        else if (*p == '0') { base = 8; p++; }
        else base = 10;
    } else if (base == 16 && *p == '0' && (p[1]=='x'||p[1]=='X')) p+=2;
    while (*p) {
        int d;
        if (*p >= '0' && *p <= '9') d = *p - '0';
        else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
        else break;
        if (d >= base) break;
        val = val * base + d;
        p++;
    }
    if (endptr) *endptr = (char *)p;
    return sign * val;
}

void print_context(unsigned int *regs) { (void)regs; }
void print_user_status(unsigned int *sp) { (void)sp; }
struct task;
void print_task_status(struct task *task) { (void)task; }
