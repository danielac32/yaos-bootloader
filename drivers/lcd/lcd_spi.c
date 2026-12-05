/*
 * SPI2 (GPSPI2) as a write-only master for the ST7796 panel.
 *
 * The clock gates, pad routing, SPI mode 3, divider-derived bit clock and
 * 64-byte PIO bursts are the Xinu ESP32-P4 sequence.  YaOS provides the
 * tick counter for timeouts; no framebuffer and no DMA are used.
 */

#include <stdint.h>
#include <string.h>
#include <kernel/systick.h>
#include "lcdhw.h"

static uint32_t spiBase;
static unsigned int timeoutTicks;
static size_t spiLenLatched;

#define SPIREG(off)	(*(volatile uint32_t *)(spiBase + (off)))
#define SPIWORD(n)	(*(volatile uint32_t *) \
			  (spiBase + P4_SPI2_W0 + 4UL * (n)))

static bool cmdBitDone(uint32_t bit)
{
	unsigned int start = systick;

	while ((SPIREG(P4_SPI2_CMD) & bit) != 0) {
		if ((unsigned int)(systick - start) > timeoutTicks)
			return false;
	}
	return true;
}

void lcdSpiSetClock(uint32_t hz)
{
	uint32_t div, cntn, cnth;

	if (hz == 0)
		hz = LCD_SPI_HZ;

	div = (P4_SPI_MODULE_CLK + hz - 1UL) / hz;
	if (div < 2UL) {
		SPIREG(P4_SPI2_CLOCK) = P4_SPI_CLK_EQU_SYSCLK;
	} else {
		if (div > 64UL)
			div = 64UL;
		cntn = div - 1UL;
		cnth = div / 2UL - 1UL;

		SPIREG(P4_SPI2_CLOCK) =
			((cntn & P4_SPI_CLK_CNT_N_MASK) << 12) |
			((cnth & P4_SPI_CLK_CNT_H_MASK) << 6) |
			(cntn & P4_SPI_CLK_CNT_L_MASK);
	}

	SPIREG(P4_SPI2_CMD) = P4_SPI_CMD_UPDATE;
	(void)cmdBitDone(P4_SPI_CMD_UPDATE);
}

uint32_t lcdSpiClockHz(void)
{
	uint32_t v = SPIREG(P4_SPI2_CLOCK);
	uint32_t div;

	if ((v & P4_SPI_CLK_EQU_SYSCLK) != 0)
		return P4_SPI_MODULE_CLK;

	div = ((v >> 12) & P4_SPI_CLK_CNT_N_MASK) + 1UL;
	return P4_SPI_MODULE_CLK / div;
}

void lcdSpiInit(uint32_t base, uint32_t hz)
{
	uint32_t user;

	spiBase = base;
	timeoutTicks = sysfreq / 10U;
	if (timeoutTicks == 0)
		timeoutTicks = 1;
	spiLenLatched = 0;

	*(volatile uint32_t *)P4_CLKRST_SOC_CTRL1 |= P4_CLK_GPSPI2_SYS;
	*(volatile uint32_t *)P4_CLKRST_SOC_CTRL2 |= P4_CLK_GPSPI2_APB;
	*(volatile uint32_t *)P4_CLKRST_PERI_CTRL116 |=
		(P4_CLK_GPSPI2_HS | P4_CLK_GPSPI2_MST);

	lcdPadToGpio(LCD_SCLK);
	lcdPadToGpio(LCD_MOSI);
	lcdMatrixOut(LCD_SCLK, P4_SIG_SPI2_CK, false);
	lcdMatrixOut(LCD_MOSI, P4_SIG_SPI2_D, false);

	SPIREG(P4_SPI2_CLK_GATE) |= (P4_SPI_GATE_CLK_EN |
				     P4_SPI_GATE_MST_ACTIVE |
				     P4_SPI_GATE_MST_SEL80);

	lcdSpiSetClock(hz);

	/* SPI mode 3, MSB first. */
	SPIREG(P4_SPI2_CTRL) = 0;
	SPIREG(P4_SPI2_MISC) |= P4_SPI_MISC_CK_IDLE;

	user = SPIREG(P4_SPI2_USER);
	user &= ~(P4_SPI_USER_CK_OUT_EDGE | P4_SPI_USER_DOUTDIN |
		  P4_SPI_USER_USR_CMD | P4_SPI_USER_USR_ADDR |
		  P4_SPI_USER_USR_DUMMY | P4_SPI_USER_USR_MISO);
	user |= P4_SPI_USER_USR_MOSI;
	SPIREG(P4_SPI2_USER) = user;

	SPIREG(P4_SPI2_CMD) = P4_SPI_CMD_UPDATE;
	cmdBitDone(P4_SPI_CMD_UPDATE);
}

static bool spiSetLen(size_t len)
{
	unsigned int start = systick;

	SPIREG(P4_SPI2_MS_DLEN) = (SPIREG(P4_SPI2_MS_DLEN) &
				   ~P4_SPI_DLEN_MASK) | (len * 8UL - 1UL);
	SPIREG(P4_SPI2_CMD) = P4_SPI_CMD_UPDATE;
	while ((SPIREG(P4_SPI2_CMD) & P4_SPI_CMD_UPDATE) != 0) {
		if ((unsigned int)(systick - start) > timeoutTicks)
			return false;
	}
	spiLenLatched = len;
	return true;
}

static bool spiBurst(const uint8_t *data, size_t len)
{
	uint32_t word[16];
	unsigned int start = systick;
	size_t i;
	uint32_t nwords;

	if (len == 0 || len > LCD_SPI_MAX_CHUNK)
		return false;

	for (i = 0; i < 16; i++)
		word[i] = 0;
	for (i = 0; i < len; i++)
		word[i / 4] |= (uint32_t)data[i] << (8UL * (i % 4));
	nwords = (uint32_t)((len + 3UL) / 4UL);

	if (len != spiLenLatched && !spiSetLen(len))
		return false;

	for (i = 0; i < nwords; i++)
		SPIWORD(i) = word[i];

	SPIREG(P4_SPI2_CMD) = P4_SPI_CMD_USR;
	while ((SPIREG(P4_SPI2_CMD) & P4_SPI_CMD_USR) != 0) {
		if ((unsigned int)(systick - start) > timeoutTicks)
			return false;
	}
	return true;
}

bool lcdSpiWrite(const uint8_t *data, size_t len)
{
	size_t n;

	if (data == NULL)
		return false;

	while (len > 0) {
		n = (len > LCD_SPI_MAX_CHUNK) ? LCD_SPI_MAX_CHUNK : len;
		if (!spiBurst(data, n))
			return false;
		data += n;
		len -= n;
	}
	return true;
}
