#ifndef __RISCV_BITOPS_H__
#define __RISCV_BITOPS_H__

static inline unsigned int __clz(unsigned int v)
{
	unsigned int n = 0;
	if (v == 0) return 32;
	if (!(v & 0xFFFF0000U)) { n += 16; v <<= 16; }
	if (!(v & 0xFF000000U)) { n += 8;  v <<= 8;  }
	if (!(v & 0xF0000000U)) { n += 4;  v <<= 4;  }
	if (!(v & 0xC0000000U)) { n += 2;  v <<= 2;  }
	if (!(v & 0x80000000U)) { n += 1; }
	return n;
}

#endif /* __RISCV_BITOPS_H__ */
