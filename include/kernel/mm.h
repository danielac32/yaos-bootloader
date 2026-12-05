#ifndef __MM_H__
#define __MM_H__

#include <types.h>

/*
 * Heap API.
 *
 * malloc()/free()/realloc()/calloc() use the fast L2MEM heap.
 * psram*() use the large PSRAM heap.
 *
 * Never mix pointers from the two families: a pointer must be freed by the
 * same allocator that produced it.
 */
void *malloc(size_t size);
void free(void *addr);
void *realloc(void *addr, size_t size);
void *calloc(size_t nmemb, size_t size);

void *psrammalloc(size_t size);
void psramfree(void *addr);
void *psramrealloc(void *addr, size_t size);
void *psramcalloc(size_t nmemb, size_t size);

size_t getfree(void);
size_t getfree_l2(void);
size_t psram_free_bytes(void);
size_t psram_total_bytes(void);

/*
 * Compatibility aliases used by the kernel and drivers.
 *
 * YaOS is L2MEM-only: kmalloc/kfree and kmalloc_l2/kfree_l2 all come from
 * the L2MEM heap.  psrammalloc/psramfree remain for the few legacy shell
 * commands that still allocate there explicitly.
 */
void *kmalloc(size_t size);
void kfree(void *addr);
void *kmalloc_l2(size_t size);
void kfree_l2(void *addr);

#endif /* __MM_H__ */
