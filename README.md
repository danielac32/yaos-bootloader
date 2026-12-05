# YaOS-P4 — bootloader gráfico para ESP32-P4

Port de **YaOS** a la placa **Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5** (ESP32-P4, RV32, doble núcleo HP + núcleo LP). En este árbol YaOS **no se usa como kernel genérico**, sino transformado en un **bootloader con interfaz gráfica** que arranca y gestiona firmwares (p. ej. Xinu) desde la flash de 16 MB.

> Basado en [yaos](https://github.com/onkwon/yaos) (onkwon). Este README describe **este port**, no el yaos original.

## Qué es y qué hace

- **Bootloader gráfico (táctil + LCD)**: pantalla de arranque (splash, auto-arranque a los 5 s) y gestor interactivo. El toque entra al gestor; el timeout arranca el firmware activo.
- **Lista de firmwares** desplazable: lee `/boot/*.bin` de la SD (FAT). `xinu.bin` queda seleccionado por defecto cuando existe.
- **Gestor de particiones sobre los 16 MB de flash**: muestra la flash completa, el espacio usado/libre y permite delimitar particiones con **tamaño personalizado** (no slots fijos desperdiciando espacio). Crear/borrar/unir y redimensionar (con huecos). Paso del editor 1 MB, tamaño mínimo 1 MB, tamaño sugerido 4 MB.
- **Persistencia de la tabla de particiones**: tabla `YPT1` (versión 1, CRC) guardada en FAT (`/boot/partitions.txt`, primaria) y como respaldo en flash en `0x000FF000` (sector); al arrancar hace fallback si FAT no está. El slot activo se persiste (`/boot/active.txt`).
- **Flasheo y arranque**: flashea un `.bin` al slot elegido y salta al firmware (`flash file <offset> <path>` y `flash boot <offset>` como comandos separados). El salto es one-way a `0x40000000 + offset` (mapa XIP).

## Mapa de flash (este port)

- Flash total: **16 MB** (`0x01000000`).
- YaOS (este bootloader): enlace en `FLASH ORIGIN=0x40005000, LENGTH=31M` (imagen en `0x5000`).
- Slots por defecto (tamaño 4 MB, ajustables por el gestor): **A** `0x100000`, **B** `0x500000`, **C** `0x900000` (el gestor permite definir otros tamaños/slots dentro de la flash).
- Xinu (firmware típico): `ORIGIN=0x40100000, LENGTH=7M` (slot A, offset `0x100000`).

## Restricciones y decisiones de diseño

- **Solo HP_L2MEM** en YaOS (la pila/datos van en L2MEM; no depender de PSRAM para el bootloader). No dañar SBL/SMP.
- Se preservan: `esp_hosted`/SDIO (C6/WiFi), **SSH/SFTP/wolfSSH**, consola serie, LCD/touch/splash.
- `/wifi.txt` conserva el formato `ssid;pass` (una red por línea).
- Preferir cambios por config/define; sin romper lo que ya funciona.

## Cómo se construye y se flashea

```sh
make CROSS_COMPILE=riscv32-unknown-elf build/yaos.bin
esptool.py --chip esp32p4 --port /dev/ttyACM0 --baud 921600 write_flash 0x5000 build/yaos.bin
```

> Nota: `make all` puede fallar por objetivos de tests (`build/results/Testfifo.txt`); el binario útil es `build/yaos.bin`.

## Integración con el sistema

Este bootloader convive con el port de **Xinu** (`/home/daniel/xinu-p4-smp`). El `httpd` de Xinu sirve y sube archivos a la SD (p. ej. la web `/index.html`); YaOS flashea/arranca los firmwares desde esos `.bin` en la SD. Documentación viva del sistema en `xinu-p4-smp/docs/port-esp32p4/00-indice.md` y el manual en `xinu-p4-smp/docs/manual/`.

## Licencia

Heredada del proyecto yaos original. Ver [LICENSE](LICENSE) y el aviso FOSSA del repositorio original.
