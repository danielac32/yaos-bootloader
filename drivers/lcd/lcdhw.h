/*
 * Private interface of the ESP32-P4 ST7796 LCD.
 *
 * Register facts were checked against ESP-IDF for the ESP32-P4:
 *   spi_reg.h       (GPSPI2 register offsets)
 *   spi_struct.h    (CMD/CTRL/CLOCK/USER/MS_DLEN/MISC/CLK_GATE fields)
 *   io_mux_struct.h (fun_wpd/fun_wpu/fun_ie/fun_drv/mcu_sel)
 *   hp_sys_clkrst_reg.h (GPSPI2 clock enables)
 *   gpio_sig_map.h  (SPI2_CK=53, SPI2_D=55)
 */

#ifndef __DRIVERS_LCDHW_H__
#define __DRIVERS_LCDHW_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <board.h>
#include <drivers/lcd.h>
#include <asm/mach/esp32p4.h>

/* GPIO register offsets. */
#define P4_GPIO_OUT_W1TS	(GPIO_BASE + 0x08UL)
#define P4_GPIO_OUT_W1TC	(GPIO_BASE + 0x0CUL)
#define P4_GPIO_OUT1_W1TS	(GPIO_BASE + 0x14UL)
#define P4_GPIO_OUT1_W1TC	(GPIO_BASE + 0x18UL)
#define P4_GPIO_ENABLE_W1TS	(GPIO_BASE + 0x24UL)
#define P4_GPIO_ENABLE_W1TC	(GPIO_BASE + 0x28UL)
#define P4_GPIO_ENABLE1_W1TS	(GPIO_BASE + 0x30UL)
#define P4_GPIO_ENABLE1_W1TC	(GPIO_BASE + 0x34UL)
#define P4_GPIO_OUT_SEL(pin)	(GPIO_BASE + 0x558UL + 4UL * (pin))
#define P4_GPIO_OUT_SEL_MASK	0x1FFUL
#define P4_GPIO_OUT_SEL_GPIO	256UL
#define P4_GPIO_OEN_SEL		(1UL << 10)

/* IO_MUX pad n at +4+4*n: WPD=7, WPU=8, IE=9, DRV=10..11, MCU_SEL=12..14. */
#define P4_IOPAD(pin)		(IO_MUX_BASE + 4UL + 4UL * (pin))
#define P4_IO_FUN_IE		(1UL << 9)
#define P4_IO_FUN_DRV_40MA	(3UL << 10)
#define P4_IO_MCU_SEL_MASK	(7UL << 12)
#define P4_IO_MCU_SEL_GPIO	(1UL << 12)

/* GPSPI2 controller. */
#define LCD_SPI_HZ		80000000UL

#define P4_SPI2_CMD		0x00UL
#define P4_SPI2_CTRL		0x08UL
#define P4_SPI2_CLOCK		0x0CUL
#define P4_SPI2_USER		0x10UL
#define P4_SPI2_MS_DLEN		0x1CUL
#define P4_SPI2_MISC		0x20UL
#define P4_SPI2_DMA_CONF	0x30UL
#define P4_SPI2_DMA_INT_CLR	0x38UL
#define P4_SPI2_DMA_INT_RAW	0x3CUL
#define P4_SPI2_W0		0x98UL
#define P4_SPI2_CLK_GATE	0xE8UL

#define P4_SPI_CMD_UPDATE	(1UL << 23)
#define P4_SPI_CMD_USR		(1UL << 24)

#define P4_SPI_CLK_CNT_L_MASK	0x3FUL
#define P4_SPI_CLK_CNT_H_MASK	0x3FUL
#define P4_SPI_CLK_CNT_N_MASK	0x3FUL
#define P4_SPI_CLK_EQU_SYSCLK	(1UL << 31)

#define P4_SPI_USER_DOUTDIN	(1UL << 0)
#define P4_SPI_USER_CK_OUT_EDGE	(1UL << 9)
#define P4_SPI_USER_USR_MOSI	(1UL << 27)
#define P4_SPI_USER_USR_MISO	(1UL << 28)
#define P4_SPI_USER_USR_DUMMY	(1UL << 29)
#define P4_SPI_USER_USR_ADDR	(1UL << 30)
#define P4_SPI_USER_USR_CMD	(1UL << 31)
#define P4_SPI_DLEN_MASK	0x3FFFFUL
#define P4_SPI_MISC_CK_IDLE	(1UL << 29)

#define P4_SPI_DMA_OUTFIFO_EMPTY (1UL << 0)
#define P4_SPI_DMA_RX_EOF_EN	(1UL << 21)
#define P4_SPI_DMA_TX_ENA	(1UL << 28)
#define P4_SPI_DMA_AFIFO_RST	(1UL << 31)
#define P4_SPI_DMA_INT_TRANS_DONE (1UL << 12)

#define P4_SPI_GATE_CLK_EN	(1UL << 0)
#define P4_SPI_GATE_MST_ACTIVE	(1UL << 1)
#define P4_SPI_GATE_MST_SEL80	(1UL << 2)

#define P4_SPI_MODULE_CLK	80000000UL

#define P4_CLKRST_SOC_CTRL1	(HP_SYS_CLKRST_BASE + 0x18UL)
#define P4_CLKRST_SOC_CTRL2	(HP_SYS_CLKRST_BASE + 0x1CUL)
#define P4_CLKRST_PERI_CTRL116	(HP_SYS_CLKRST_BASE + 0x80UL)
#define P4_CLK_GPSPI2_SYS	(1UL << 0)
#define P4_CLK_GPSPI2_APB	(1UL << 19)
#define P4_CLK_GPSPI2_HS	(1UL << 3)
#define P4_CLK_GPSPI2_MST	(1UL << 20)

#define P4_SIG_SPI2_CK		53U
#define P4_SIG_SPI2_D		55U

#define LCD_SPI_MAX_CHUNK	64U

void lcdSpiInit(uint32_t base, uint32_t hz);
void lcdSpiSetClock(uint32_t hz);
uint32_t lcdSpiClockHz(void);
bool lcdSpiWrite(const uint8_t *data, size_t len);

void lcdPadToGpio(uint8_t pin);
void lcdMatrixOut(uint8_t pin, uint32_t sig, bool oenFromEnable);
void lcdPinSetup(uint8_t pin, bool level);
void lcdPinWrite(uint8_t pin, bool level);

bool lcdPanelInit(void);
bool lcdPanelOrient(uint8_t rot);
void lcdPanelBacklight(bool on);
void lcdPanelFill(uint16_t color);
void lcdPanelFillRect(int x, int y, int w, int h, uint16_t color);
void lcdPanelPixel(int x, int y, uint16_t color);
void lcdPanelText(const char *s, int x, int y, uint16_t fg, uint16_t bg);
void lcdPanelBlit(int x, int y, int w, int h, const uint16_t *img);
void lcdPanelDemo(void);
uint32_t lcdPanelSpeed(int iters);

#endif /* __DRIVERS_LCDHW_H__ */
