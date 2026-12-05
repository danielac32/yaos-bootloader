#ifndef __MACH_ESP32P4_UART_H__
#define __MACH_ESP32P4_UART_H__

/*
 * ESP32-P4 UART control/status registers and board wiring.
 *
 * Ported from Xinu's device/uart-esp32p4/p4uart.h and uartHwInit.c so the
 * offsets and bit positions stay in one place instead of being open-coded in
 * the driver.  UART0_BASE and HP_SYS_CLKRST_BASE come from esp32p4.h.
 */

#include <stdint.h>
#include <asm/mach/esp32p4.h>

struct p4_uart_csreg {
	volatile uint32_t fifo;     /* 0x00  RX read / TX write                */
	volatile uint32_t int_raw;  /* 0x04                                    */
	volatile uint32_t int_st;   /* 0x08                                    */
	volatile uint32_t int_ena;  /* 0x0C                                    */
	volatile uint32_t int_clr;  /* 0x10                                    */
	volatile uint32_t clkdiv;   /* 0x14  CLKDIV[11:0], CLKDIV_FRAG[23:20] */
	volatile uint32_t rx_filt;  /* 0x18                                    */
	volatile uint32_t status;   /* 0x1C  RXFIFO_CNT[7:0], TXFIFO_CNT[23:16]*/
	volatile uint32_t conf0;    /* 0x20  PARITY, PARITY_EN, BIT_NUM, ...   */
	volatile uint32_t conf1;    /* 0x24  RX/TX FIFO empty thresholds       */
};

/* Interrupt bits (INT_RAW/INT_ST/INT_ENA/INT_CLR) */
#define P4_UART_INT_RXFIFO_FULL  (1UL << 0)
#define P4_UART_INT_TXFIFO_EMPTY (1UL << 1)
#define P4_UART_INT_RXFIFO_OVF   (1UL << 4)
#define P4_UART_INT_BRK_DET      (1UL << 7)
#define P4_UART_INT_RXFIFO_TOUT  (1UL << 8)
#define P4_UART_INT_ALL          0xFFFFFFFFUL

/* STATUS fields */
#define P4_UART_STATUS_RXCNT(s) (((s) >> 0) & 0xFFUL)
#define P4_UART_STATUS_TXCNT(s) (((s) >> 16) & 0xFFUL)

/* CONF0/CONF1.  The internal loopback bit is 12 on the P4; bit 21 is sw_rts.
 * mem_clk_en (bit 20) gates the FIFO RAM and must stay on. */
#define P4_UART_CONF0_8N1        (3UL << 2)
#define P4_UART_CONF0_LOOPBACK   (1UL << 12)
#define P4_UART_CONF0_MEM_CLK_EN (1UL << 20)
#define P4_UART_CONF0_RXFIFO_RST (1UL << 22)
#define P4_UART_CONF0_TXFIFO_RST (1UL << 23)
#define P4_UART_CONF1_CLK_EN     (1UL << 21)

/* UART0 source clock (ROM leaves UART0 on the 40 MHz XTAL) */
#define P4_UART_SCLK             40000000UL
#define P4_UART_CLKDIV(baud) \
	(((P4_UART_SCLK) + (baud) / 2UL) / (baud))
#define P4_UART_DEFAULT_BAUD     115200UL

/* Register offsets beyond the hand-written struct above. */
#define P4_UART_TOUT_CONF        0x64
#define P4_UART_RXD_CNT          0x84
#define P4_UART_CLK_CONF         0x88
#define P4_UART_REG_UPDATE       0x98

#define P4_UART_CLK_EN_BITS      ((1UL << 24) | (1UL << 25))
#define P4_UART_TOUT_BITS        10UL

/* HP_SYS_CLKRST source clock control for UART0 (IDF peri_clk_ctrl110):
 * bit 26 reg_uart0_clk_en, bits[25:24] src_sel, bits[7:0] sclk_div_num. */
#define P4_UART0_CLK_CTRL        (HP_SYS_CLKRST_BASE + 0x128)

/* Helpers to reach registers past the struct and to wire the RXD pad. */
#define P4_REG(regptr, off) \
	(*(volatile uint32_t *)((uint8_t *)(regptr) + (off)))

#define P4_GPIO_IN_SEL(i) \
	(*(volatile uint32_t *)(GPIO_BASE + 0x158UL + 4UL * (i)))
#define P4_IOMUX_PAD(n) \
	(*(volatile uint32_t *)(IO_MUX_BASE + 4UL + 4UL * (n)))

#define P4_UART0_RXD_IN_IDX      10
#define P4_UART0_RXD_PAD         38

#endif /* __MACH_ESP32P4_UART_H__ */
