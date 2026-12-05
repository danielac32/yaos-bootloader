#include <foundation.h>
#include "shell.h"

#include <string.h>
#include <fs/fs.h>
#include <kernel/syscall.h>
#include <drivers/power.h>

static const char *chgtext(uint8_t code)
{
	switch (code) {
	case POWER_CHG_TRICKLE:
		return "precarga";
	case POWER_CHG_FAST:
		return "corriente constante";
	case POWER_CHG_ABSORB:
		return "tension constante";
	case POWER_CHG_DONE:
		return "completada";
	case POWER_CHG_NONE:
		return "inactiva";
	default:
		return "reservado";
	}
}

static const char *curtext(uint8_t code)
{
	switch (code) {
	case POWER_CUR_STANDBY:
		return "en reposo";
	case POWER_CUR_CHARGE:
		return "hacia la bateria";
	case POWER_CUR_DISCHARGE:
		return "de la bateria";
	default:
		return "reservada";
	}
}

static int cmd_power(int argc, char **argv)
{
	power_info_t info;
	int fd, rc;

	if (argc == 2 && strcmp(argv[1], "--help") == 0) {
		printf("Usage: %s\n\n", argv[0]);
		printf("Description:\n");
		printf("\tBattery charge, cell voltage and charger state as read\n");
		printf("\tfrom the AXP2101 PMIC through /dev/power0.\n");
		return 0;
	}

	if (argc > 1) {
		fprintf(stderr, "%s: demasiados argumentos\n", argv[0]);
		return -1;
	}

	fd = open("/dev/power0", O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "%s: /dev/power0 no disponible (PMIC ausente)\n",
			argv[0]);
		return -1;
	}

	rc = ioctl(fd, POWER_CTRL_INFO, &info);
	close(fd);

	if (rc < 0) {
		fprintf(stderr, "%s: no se pudo leer el PMIC\n", argv[0]);
		return -1;
	}

	printf("bateria:  %u %%\n", (unsigned)info.percent);
	printf("tension:  %u mV\n", (unsigned)info.vbat_mv);
	printf("cargador: %s\n", chgtext(info.charge));
	printf("corriente: %s\n", curtext(info.current));

	printf("entrada:  VBUS %s, bateria %s, sistema %s\n",
	       info.vbus_good ? "valida" : "ausente",
	       info.battery ? "presente" : "ausente",
	       info.system_on ? "encendido" : "apagado");

	return 0;
}
REGISTER_CMD(power, cmd_power, "battery and charger state (AXP2101)");
