#ifndef __RISCV_LOCK_H__
#define __RISCV_LOCK_H__

#include <types.h>

#define __ldrex(addr)		__atomic_load_n((lock_t *)(addr), __ATOMIC_RELAXED)
#define __strex(value, addr)	({ __atomic_store_n((lock_t *)(addr), (value), __ATOMIC_RELAXED); 0; })
#define __clrex()		__asm__ __volatile__("" ::: "memory")

static inline void atomic_sub(int i, lock_t *counter)
{
	__atomic_sub_fetch(counter, i, __ATOMIC_SEQ_CST);
}

static inline void atomic_add(int i, lock_t *counter)
{
	__atomic_add_fetch(counter, i, __ATOMIC_SEQ_CST);
}

/* UNLOCKED == 1. write lock: 1 -> 0. read lock: >0 -> +1 */
static inline void read_lock_spinning(lock_t *lock)
{
	while (1) {
		int v = __atomic_load_n(lock, __ATOMIC_ACQUIRE);
		if (v > 0) {
			if (__atomic_compare_exchange_n(lock, &v, v + 1, 0,
					__ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
				break;
		}
	}
	__asm__ __volatile__("fence rw, rw" ::: "memory");
}

static inline void write_lock_spinning(lock_t *lock)
{
	while (1) {
		int v = UNLOCKED;
		if (__atomic_compare_exchange_n(lock, &v, 0, 0,
				__ATOMIC_ACQ_REL, __ATOMIC_RELAXED))
			break;
	}
	__asm__ __volatile__("fence rw, rw" ::: "memory");
}

struct semaphore;
void __semaphore_dec(struct semaphore *sem, int ms);
int __semaphore_dec_wait(struct semaphore *sem, int ms);
void __semaphore_inc(struct semaphore *sem);
void __lock_atomic(lock_t *counter);
void __unlock_atomic(lock_t *counter);

#endif /* __RISCV_LOCK_H__ */
