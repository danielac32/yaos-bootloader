/*
 * GPIO/IO_MUX operations for the LCD panel.
 *
 * Pads 0..31 live in OUT/ENABLE, 32..54 in OUT1/ENABLE1.  SPI clock and
 * MOSI keep their output enable under the controller, while CS/DC/RST/BL
 * are plain GPIO outputs.
 */

#include <stdint.h>
#include "lcdhw.h"

#define PIN_IN_LOW_WORD(pin)	((pin) < 32U)

void lcdPadToGpio(uint8_t pin)
{
	volatile uint32_t *padptr = (volatile uint32_t *)P4_IOPAD(pin);
	uint32_t val;

	val = *padptr;
	val &= ~P4_IO_MCU_SEL_MASK;
	val |= P4_IO_MCU_SEL_GPIO | P4_IO_FUN_IE | P4_IO_FUN_DRV_40MA;
	*padptr = val;
}

void lcdMatrixOut(uint8_t pin, uint32_t sig, bool oenFromEnable)
{
	volatile uint32_t *regptr = (volatile uint32_t *)P4_GPIO_OUT_SEL(pin);
	uint32_t val;

	val = *regptr;
	val &= ~(P4_GPIO_OUT_SEL_MASK | P4_GPIO_OEN_SEL);
	val |= (sig & P4_GPIO_OUT_SEL_MASK);
	if (oenFromEnable)
		val |= P4_GPIO_OEN_SEL;
	*regptr = val;
}

void lcdPinWrite(uint8_t pin, bool level)
{
	uint32_t mask = 1UL << (PIN_IN_LOW_WORD(pin) ? pin : pin - 32U);

	if (PIN_IN_LOW_WORD(pin)) {
		*(volatile uint32_t *)(level ? P4_GPIO_OUT_W1TS :
				       P4_GPIO_OUT_W1TC) = mask;
	} else {
		*(volatile uint32_t *)(level ? P4_GPIO_OUT1_W1TS :
				       P4_GPIO_OUT1_W1TC) = mask;
	}
}

void lcdPinSetup(uint8_t pin, bool level)
{
	uint32_t mask = 1UL << (PIN_IN_LOW_WORD(pin) ? pin : pin - 32U);

	lcdPadToGpio(pin);
	lcdMatrixOut(pin, P4_GPIO_OUT_SEL_GPIO, true);

	/* Set the level before enabling the output: no glitch on CS or DC. */
	lcdPinWrite(pin, level);

	if (PIN_IN_LOW_WORD(pin))
		*(volatile uint32_t *)P4_GPIO_ENABLE_W1TS = mask;
	else
		*(volatile uint32_t *)P4_GPIO_ENABLE1_W1TS = mask;
}
