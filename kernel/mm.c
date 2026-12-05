/*
 * Kernel memory management.
 *
 * Two first-fit heaps are kept alive for the whole life of the system:
 *
 *   L2MEM : fast internal SRAM, used by malloc()/free()/realloc()/calloc().
 *   PSRAM : large external RAM, used by psrammalloc() and friends.
 *
 * The historical kmalloc/kfree names are kept as aliases so drivers can be
 * migrated without touching every call site:
 *
 *   kmalloc()/kfree()       -> malloc()/free()   (L2MEM)
 *   kmalloc_l2()/kfree_l2() -> malloc()/free()   (L2MEM)
 *
 * YaOS is a minimal bootloader now: every kernel/driver allocation, task
 * stack and heap lives in internal L2MEM.  The psram* family is kept only
 * for a few legacy shell commands; the boot path never touches PSRAM.
 */

#include <kernel/page.h>
#include <kernel/mm.h>
#include <kernel/task.h>
#include <kernel/init.h>
#include <kernel/lock.h>
#include <lib/firstfit.h>
#include <string.h>
#include <error.h>
#include <io.h>
#include <bitops.h>

extern char _ram_start, _ram_size, _ram_end, _ebss;
extern char _psram_start, _psram_end;

#ifndef CONFIG_PAGING

struct heap {
	heap_t pool;
	size_t free;
	const char *name;
	bool ready;
};

static struct heap l2_heap = {
	.name = "L2MEM",
};

static struct heap psram_heap = {
	.name = "PSRAM",
};

/* Low-water mark of the PSRAM heap, kept for `ps`. */
unsigned int mem_bottom = -1;

static bool heap_owns(const struct heap *h, const void *addr)
{
	return h->ready
		&& addr >= h->pool.base
		&& addr < h->pool.limit;
}

static void *heap_alloc(struct heap *h, size_t size)
{
	void *p;
	size_t used;
	unsigned int irqflag;

	if (!h->ready || !size || !is_honored())
		return NULL;

retry:
	spin_lock_irqsave(nospin, irqflag);
	p = ff_alloc(&h->pool, size);
	spin_unlock_irqrestore(nospin, irqflag);

	if (!p) {
		if (kill_zombie())
			goto retry;
		return NULL;
	}

	used = ff_size(p);
	if (h->free >= used)
		h->free -= used;
	else
		h->free = 0;

	if (h == &psram_heap && mem_bottom > h->free)
		mem_bottom = h->free;

	return p;
}

static void heap_free(struct heap *h, void *addr)
{
	size_t used;
	unsigned int irqflag;

	if (!addr || !h->ready || !is_honored())
		return;

	if (!heap_owns(h, addr)) {
		error("free: %p does not belong to %s heap", addr, h->name);
		return;
	}

	used = ff_size(addr);

	spin_lock_irqsave(nospin, irqflag);
	ff_free(&h->pool, addr);
	spin_unlock_irqrestore(nospin, irqflag);

	h->free += used;
}

static void *heap_realloc(struct heap *h, void *addr, size_t size)
{
	void *p;
	size_t old;

	if (!addr)
		return heap_alloc(h, size);

	if (!size) {
		heap_free(h, addr);
		return NULL;
	}

	if (!heap_owns(h, addr)) {
		error("realloc: %p does not belong to %s heap", addr, h->name);
		return NULL;
	}

	old = ff_size(addr);
	if (size <= old)
		return addr;

	p = heap_alloc(h, size);
	if (!p)
		return NULL;

	memcpy(p, addr, old);
	heap_free(h, addr);

	return p;
}

static void *heap_calloc(struct heap *h, size_t nmemb, size_t size)
{
	size_t total;
	void *p;

	total = nmemb * size;
	if (nmemb && total / nmemb != size)
		return NULL;

	p = heap_alloc(h, total);
	if (p)
		memset(p, 0, total);

	return p;
}

void *malloc(size_t size)
{
	return heap_alloc(&l2_heap, size);
}

void free(void *addr)
{
	heap_free(&l2_heap, addr);
}

void *realloc(void *addr, size_t size)
{
	return heap_realloc(&l2_heap, addr, size);
}

void *calloc(size_t nmemb, size_t size)
{
	return heap_calloc(&l2_heap, nmemb, size);
}

void *psrammalloc(size_t size)
{
	return heap_alloc(&psram_heap, size);
}

void psramfree(void *addr)
{
	heap_free(&psram_heap, addr);
}

void *psramrealloc(void *addr, size_t size)
{
	return heap_realloc(&psram_heap, addr, size);
}

void *psramcalloc(size_t nmemb, size_t size)
{
	return heap_calloc(&psram_heap, nmemb, size);
}

void *kmalloc(size_t size)
{
	return malloc(size);
}

void kfree(void *addr)
{
	free(addr);
}

void *kmalloc_l2(size_t size)
{
	return malloc(size);
}

void kfree_l2(void *addr)
{
	free(addr);
}

size_t getfree(void)
{
	/* YaOS is L2MEM-only: report the heap the boot path actually uses. */
	return l2_heap.free;
}

size_t getfree_l2(void)
{
	return l2_heap.free;
}

static void heap_setup(struct heap *h, void *start, void *end)
{
	size_t size;

	size = heap_init(&h->pool, start, end);
	h->free = size;
	h->ready = size > 0;
}

void __init free_bootmem()
{
	/* The boot stack lives at the top of HP_L2MEM, outside the L2MEM
	 * heap.  There is nothing to hand back to the allocator. */
}

void __init mm_init()
{
	/* PSRAM: large buffers, task stacks and file systems. */
	heap_setup(&psram_heap, &_psram_start, &_psram_end);

	/* L2MEM: from the end of BSS up to the boot-stack guard.
	 *
	 * The mask ROM keeps its spiflash legacy table, cache callbacks and a
	 * few other pointers in the last page of the 0x4ff30000 64 KB block
	 * (esp32p4.rom.eco0_4.ld: 0x4ff3ffc8..0x4ff3fff8).  Those cells are
	 * ordinary L2MEM, so the heap must not hand them out: the ROM's
	 * esp_rom_spiflash_*() and Cache_*() entry points read them and would
	 * jump through whatever the allocator left there.  Start the heap
	 * after that page. */
	{
		unsigned int start = ALIGN_WORD((unsigned int)&_ebss);
		unsigned int end = (unsigned int)&_ram_end - 2048;

		if (start < 0x4ff40000u)
			start = 0x4ff40000u;

		if (end > start + 1024)
			heap_setup(&l2_heap, (void *)start, (void *)end);
	}
}

#else /* CONFIG_PAGING */

static struct buddy buddy;

#define addr2page(addr, node)		(&(node)->mem_map[addr2idx(addr, node)])

static inline unsigned int addr2idx(void *addr, struct buddy *node)
{
	return PAGE_NR((unsigned int)addr -
			(unsigned int)(node->mem_map->addr));
}

static void *page_alloc(size_t size)
{
	struct page *page;
	unsigned int nr_pages;
	int order;

	if (!size || !is_honored())
		return NULL;

	nr_pages = (size - 1) >> PAGE_SHIFT;
	order = fls(nr_pages);

retry:
	page = alloc_pages(&buddy, order);
	if (page)
		return page->addr;

	warn("Low memory");

	if (kill_zombie())
		goto retry;

	error("Out of memory");
	return NULL;
}

static void page_free(void *addr)
{
	struct page *page;
	struct buddy *node = &buddy;

	if (!addr || !is_honored())
		return;

	page = addr2page(addr, node);
	if (GET_PAGE_FLAG(page) & PAGE_BUDDY)
		return;

	free_pages(node, page);
}

static size_t page_size(void *addr)
{
	struct page *page = addr2page(addr, &buddy);

	return (1U << GET_PAGE_ORDER(page)) * PAGESIZE;
}

void *malloc(size_t size)
{
	return page_alloc(size);
}

void free(void *addr)
{
	page_free(addr);
}

void *realloc(void *addr, size_t size)
{
	void *p;
	size_t old;

	if (!addr)
		return malloc(size);

	if (!size) {
		free(addr);
		return NULL;
	}

	old = page_size(addr);
	if (size <= old)
		return addr;

	p = malloc(size);
	if (!p)
		return NULL;

	memcpy(p, addr, old);
	free(addr);

	return p;
}

void *calloc(size_t nmemb, size_t size)
{
	size_t total;
	void *p;

	total = nmemb * size;
	if (nmemb && total / nmemb != size)
		return NULL;

	p = malloc(total);
	if (p)
		memset(p, 0, total);

	return p;
}

void *psrammalloc(size_t size)
{
	return malloc(size);
}

void psramfree(void *addr)
{
	free(addr);
}

void *psramrealloc(void *addr, size_t size)
{
	return realloc(addr, size);
}

void *psramcalloc(size_t nmemb, size_t size)
{
	return calloc(nmemb, size);
}

void *kmalloc(size_t size)
{
	return malloc(size);
}

void kfree(void *addr)
{
	free(addr);
}

void *kmalloc_l2(size_t size)
{
	return malloc(size);
}

void kfree_l2(void *addr)
{
	free(addr);
}

void __init free_bootmem()
{
	/* The boot stack lives at the top of HP_L2MEM, outside the heap. */
}

size_t getfree()
{
#ifdef CONFIG_DEBUG
	return show_buddy_all(&buddy) * PAGESIZE;
#else
	return buddy.nr_free * PAGESIZE;
#endif
}

size_t getfree_l2()
{
	return 0;
}

void __init mm_init()
{
	unsigned int start = ALIGN_PAGE((unsigned int)&_psram_start);
	unsigned int end = (unsigned int)&_psram_end - 1;
	unsigned int nr_pages = PAGE_NR(end) - PAGE_NR(start) + 1;
	struct page *page = (struct page *)ALIGN_PAGE((unsigned int)&_ebss);

	buddy.mem_map = page;
	while (start < end) {
		page->flags = 0;
		page->addr = (void *)start;
		links_init(&page->list);
		start += PAGESIZE;
		page++;
	}
	buddy_init(&buddy, nr_pages, buddy.mem_map);
}

#endif /* CONFIG_PAGING */

size_t heap_init(void *pool, void *start, void *end)
{
	return ff_freelist_init(pool, start, end);
}

void *sys_brk(size_t size)
{
	return kmalloc(size);
}


size_t psram_free_bytes(void)
{
	return psram_heap.free;
}

size_t psram_total_bytes(void)
{
	return (size_t)&_psram_end - (size_t)&_psram_start;
}
