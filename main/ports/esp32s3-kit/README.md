# Kit cMESYS ESP32-S3

Una consola portátil de componentes comerciales que ejecuta los drivers de cMESYS: las recreativas, los ordenadores (QL, Spectrum, CPC, C64, MSX, Apple II, BBC, Oric, Exelvision) y las consolas de los frontends del CYD, y además los ordenadores de megas de la RP2350 y la TTGO VGA32 (Amiga 500, Atari ST, Apple IIGS, Macintosh Plus y II, Spectrum Next, SAM Coupé, BBC Master 128).

- **Placa**: ESP32-S3-DevKitC-1 **N16R8**, con 16 MB de flash y 8 MB de PSRAM octal. Sirve también un clon con el mismo patillaje.
- **Pantalla**: TFT SPI de 2,8" y 320x240 con ILI9341, táctil XPT2046 y ranura microSD. Es el módulo rojo «2.8 TFT SPI 240x320».
- **Sonido**: amplificador I2S MAX98357A y un altavoz de 4 a 8 Ω.
- **Mandos**: cruceta, A, B, X, Y, START y SELECT. SELECT es el botón BOOT de la placa.
- **Teclado y ratón**: USB, en un conector USB-A conectado a los GPIO 19 y 20.

![Circuito](wiring.svg)

Hay cuatro dibujos y todos salen de `kit_pins.h`, así que usan los mismos pines que el firmware:

- `wiring.svg` (`gen_wiring.py`): el circuito con los cables de señal, con los dos conectores de la DevKit en su orden real.
- `schematic.svg` (`gen_schematic.py`): cada pin de cada módulo con la señal a la que va.
- `cmesys_s3kit.ckt` (`gen_cirkit.py`): el proyecto para [Cirkit Designer](https://www.cirkitdesigner.com/), con todas las piezas (con su dibujo y sus pines) y los 46 cables. Se abre en Cirkit Designer como cualquier `.ckt`.
- `cmesys_s3kit.fzz` (`gen_fritzing.py`): el proyecto para [Fritzing](https://fritzing.org/) (probado con la 1.0.1). Lleva dentro sus propias piezas, porque Fritzing no trae la DevKitC-1, el TFT ni el MAX98357A, así que se abre sin instalar nada. Tiene tres vistas:
  - Protoboard: todos los cables (5V rojo, 3V3 naranja, GND negro).
  - Esquema: un cable corto y una etiqueta de red en cada pin; las etiquetas con el mismo nombre son la misma red.
  - PCB: las huellas de los módulos (pines de 0,1"), sin rutar.

## Componentes

| Cant. | Componente | Notas |
|---|---|---|
| 1 | ESP32-S3-DevKitC-1 N16R8 | WROOM-1 con flash quad a 3,3 V. No sirve la **N16R8V** (WROOM-2, flash octal a 1,8 V). |
| 1 | Módulo TFT 2,8" SPI 240x320, ILI9341, con táctil y microSD | Lleva regulador, así que VCC va a 5 V. Si tu módulo es ST7789, compila con `LCD=st7789`. |
| 1 | MAX98357A (placa) | Con SD a VIN sale en mono, (L+R)/2. Con GAIN sin conectar da 9 dB. |
| 1 | Altavoz de 4 a 8 Ω, 2-3 W (de 28 a 40 mm) | |
| 9 | Pulsadores de 6x6 o 12x12 mm | Van entre el GPIO y GND, sin resistencias porque se usa el pull-up interno. |
| 1 | Conector USB-A hembra en placa (breakout) | Es para el teclado y/o el ratón USB. |
| 1 | Tarjeta microSD (FAT32) | Contiene las ROMs y los juegos, en `roms/<set>/` y en las carpetas de medios de cada máquina. |
| — | Placa perforada o protoboard grande, cables dupont | |
| 1 | Cargador USB-C de 5 V y 2 A | El amplificador pide picos de unos 600 mA. |

## Conexiones

Todas las masas van juntas. «5V» es el pin 5V de la DevKit, que llega desde el USB-C «UART».

**Pantalla (SPI2) y táctil**

| Módulo TFT | DevKit |
|---|---|
| VCC | 5V |
| GND | GND |
| CS | GPIO10 |
| RESET | 3V3 (se resetea por software) |
| DC/RS | GPIO9 |
| SDI (MOSI) | GPIO11 |
| SCK | GPIO12 |
| LED | GPIO18 |
| SDO (MISO) | sin conectar |
| T_CLK | GPIO4 |
| T_CS | GPIO7 |
| T_DIN | GPIO5 |
| T_DO | GPIO6 |
| T_IRQ | sin conectar |

**microSD del módulo (SPI3)**

| Módulo TFT | DevKit |
|---|---|
| SD_CS | GPIO42 |
| SD_MOSI | GPIO41 |
| SD_MISO | GPIO40 |
| SD_SCK | GPIO39 |

**Amplificador**

| MAX98357A | DevKit |
|---|---|
| VIN | 5V |
| GND | GND |
| SD | VIN |
| GAIN | sin conectar |
| DIN | GPIO17 |
| BCLK | GPIO15 |
| LRC | GPIO16 |
| + / − | altavoz |

**Pulsadores** (cada uno entre su GPIO y GND)

| Botón | GPIO | Botón | GPIO |
|---|---|---|---|
| ARRIBA | 1 | A | 46 |
| ABAJO | 2 | B | 45 |
| IZQUIERDA | 21 | X | 14 |
| DERECHA | 47 | Y | 13 |
| START | 8 | SELECT | 0 (el BOOT de la placa) |

A y B están en los pines de arranque 46 y 45. Al encender, la placa los lee a 0 con sus pull-downs. Un pulsador a GND solo puede dejarlos a 0, así que no afecta al arranque. Por el mismo motivo **no hay que poner resistencias de pull-up externas en esos dos pines**.

**USB (host)**

| USB-A hembra | DevKit |
|---|---|
| VBUS | 5V |
| D− | GPIO19 |
| D+ | GPIO20 |
| GND | GND |

El USB-C «USB» de la DevKit oficial no da 5 V a lo que se conecta en modo host, y por eso se usa un conector aparte. Algunos clones tienen un puente «USB-OTG» que se puede soldar para usar ese USB-C con un adaptador OTG.

Pines libres: 3, 38 y 48. Los dos últimos son el LED RGB de la placa, según la revisión.

## Compilar y grabar

Hace falta ESP-IDF 5.3 (`. $IDF_PATH/export.sh`):

```
./build_s3kit.sh                 # todas las máquinas -> dist/<id>_s3kit_full.bin
./build_s3kit.sh ql amiga        # algunas
ROMS=external ./build_s3kit.sh   # sin ROMs dentro (de la microSD)
LCD=st7789 ./build_s3kit.sh      # para un módulo con ST7789
idf.py -B build/s3kit-ql -DBOARD=s3kit -DGAME=ql build    # una, a mano
```

Para grabar, conecta el USB-C «UART»:

```
esptool.py --chip esp32s3 -b 921600 write_flash 0x0 dist/<id>_s3kit_full.bin
```

## Uso

La primera vez sale la **calibración del táctil**: hay que tocar las cruces. Después aparece el menú de ajustes del CYD, con inversión de color, BGR, giro de 180° y volumen. Si se mantiene SELECT al encender, se vuelve a ese menú.

Los frontends del CYD (`<máquina>_cyd.c`) funcionan sin cambios, porque el kit les ofrece lo mismo que el CYD:

| En el CYD | En el kit |
|---|---|
| Pantalla táctil (las zonas de cada máquina) | la del módulo TFT |
| Nunchuk: palanca, Z y C | la cruceta, A y B, o los cursores, Ctrl y Alt del teclado |
| Botón BOOT (toque: moneda o la acción de la máquina; mantenido: menú) | SELECT, o F1 |
| Consola serie (lo que se teclea entra en la máquina) | el teclado USB; START es Enter, X es Espacio e Y es F12 (TURBO) |
| Ratón (pistolas y Star Wars) | el ratón USB |

En los ordenadores de megas (`<máquina>_pico.c`), el teclado USB funciona como teclado, el ratón USB como ratón y los botones como un mando. En ese mando A, B, X e Y son los botones 1 a 4, SELECT es la moneda y START es start.

El USB admite un solo dispositivo: un teclado, un ratón o un receptor con los dos, que es lo habitual en los combos inalámbricos. No admite hubs. Las teclas se repiten al mantenerlas pulsadas, tras medio segundo.

## Archivos

| Archivo | Qué hace |
|---|---|
| `kit_pins.h` | Los pines. Es el bloque de pines de `ports/esp32-cyd/cyd.h` cuando se compila con `CMESYS_S3KIT`. |
| `kit_input.c/.h` | Los pulsadores y el USB host HID (boot protocol), que hacen de Nunchuk, de BOOT, de consola serie (`uart_read_bytes` envuelto), de ratón y de mando. |
| `i2s_audio.c` | La API `dac_audio.h` del CYD sobre el MAX98357A. El ESP32-S3 no tiene DAC. |
| `pico_kit.c` | La API `pico_port.h` de la RP2350 para los ordenadores de megas, que es `pico_vga32.c` adaptado a la pantalla, el USB y los botones del kit. |
| `gen_wiring.py`, `wiring.svg` | El circuito con sus cables. |
| `gen_schematic.py`, `schematic.svg` | El esquema de conexiones por señales. |
| `gen_fritzing.py`, `cmesys_s3kit.fzz` | El proyecto de Fritzing: un zip con `cmesys_s3kit.fz` (las piezas colocadas, los cables y las etiquetas de red) y cada pieza del kit (`part.*.fzp` y sus dibujos `svg.<vista>.*.svg`). |
| `gen_cirkit.py`, `cmesys_s3kit.ckt` | El proyecto de Cirkit Designer: un zip con `cirkitFile.json` (las piezas colocadas, los cables y las redes), `jsons/user_defined.json` (las piezas: dibujo, tamaño y pines) y los dibujos. |

El resto es el puerto del CYD (`ports/esp32-cyd/cyd.c`): la pantalla SPI con DMA, el táctil, el menú de ajustes en NVS y el informe de cuelgues. Con un ILI9341 se usa además su secuencia de alimentación y gamma.
