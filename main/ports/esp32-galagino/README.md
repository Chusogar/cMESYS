# cMESYS en el montaje de Galagino

El montaje en protoboard de [Galagino](https://github.com/harbaum/galagino), de Till Harbaum, ejecuta el Spectrum 48K de cMESYS sin cambiar ningún cable. Se usa la configuración por defecto de Galagino, sin `CHEAP_YELLOW_DISPLAY_CONF`. Si quieres cargar juegos, añade un lector microSD en el mismo bus que la pantalla.

- **Placa**: ESP32 DevKit (ESP32 clásico, por ejemplo la DevKit V4) con 4 MB de flash. No hace falta PSRAM.
- **Pantalla**: TFT SPI de 2,8" y 320x240 con ILI9341, sin táctil. Para un ST7789, compila con `LCD=st7789`.
- **Sonido**: el DAC del ESP32 en GPIO25 va a un amplificador con altavoz, igual que en Galagino.
- **Mandos**: 7 pulsadores entre el GPIO y GND. No llevan resistencias porque se usa el pull-up interno.
- **microSD (opcional)**: un módulo lector en el bus de la pantalla, con CS en GPIO17 y MISO en GPIO19.

El firmware usa el frontend del CYD (`<máquina>_cyd.c`) sobre el puerto del CYD (`ports/esp32-cyd/cyd.c`) con los pines de `galagino_pins.h`. Como no hay táctil, los menús se manejan con los botones. `galagino_input.c` hace que los botones funcionen como el Nunchuk y el botón BOOT del CYD.

## Conexiones

| Señal | GPIO | Notas |
|---|---|---|
| TFT SCK | 18 | VSPI (sus pines IO_MUX) |
| TFT MOSI (SDI) | 23 | |
| TFT CS | 5 | |
| TFT DC | 32 | |
| TFT RESET | 27 | |
| TFT LED (retroiluminación) | 13 | |
| TFT VCC / GND | 3V3 o 5V / GND | según el regulador del módulo |
| Audio | 25 | DAC 1 al amplificador (PAM8302, LM386…); GND común |
| START | 22 | |
| COIN | 21 | |
| IZQUIERDA | 33 | |
| DERECHA | 14 | |
| ABAJO | 15 | pin de arranque: no lo pulses al encender |
| ARRIBA | 4 | |
| FIRE | 12 | pin de arranque: no lo pulses al encender (alto = flash de 1,8 V) |
| microSD SCK / MOSI | 18 / 23 | los de la pantalla |
| microSD MISO | 19 | |
| microSD CS | 17 | |
| microSD VCC | 5V (o 3V3) | según el módulo |

GPIO16 es la tira WS2812 opcional de Galagino y no se usa.

## Proyecto de Fritzing

`cmesys_galagino.fzz` (`gen_fritzing.py`, a partir de `galagino_pins.h`) es este montaje en [Fritzing](https://fritzing.org/), probado con la 1.0.1. Lleva:

- Una ESP32-DevKitC V4 con ESP32-WROOM-32D (38 pines).
- El TFT ILI9341.
- El lector microSD en el bus de la pantalla.
- Un amplificador PAM8302 en el DAC (GPIO25): A+ al GPIO25 y A− a GND, con su altavoz.
- Los 7 pulsadores.

Las piezas van dentro del `.fzz`, así que se abre sin instalar nada. Tiene tres vistas:

- Protoboard: todos los cables.
- Esquema: etiquetas de red en cada pin.
- PCB: las huellas, sin rutar.

Las piezas y el proyecto los genera `ports/esp32s3-kit/gen_fritzing.py`.

## Controles del Spectrum

| Botón | Qué hace |
|---|---|
| Cruceta + FIRE | el joystick: Cursor (CAPS+5-8, disparo 0), Kempston, Sinclair (6-0) o QAOP + ESPACIO, a elegir en el menú (se guarda) |
| START | ESPACIO |
| START + FIRE | ENTER |
| COIN (toque) | abre o cierra el teclado en pantalla |
| COIN (mantenido) | el menú: juegos de la microSD (.tap .tzx .sna .z80 …), cinta play/pausa, TURBO, joystick |
| COIN al encender | el menú de ajustes: invertir colores, RGB/BGR, girar 180°, volumen |

**Teclado en pantalla**: ocupa las 80 líneas de arriba con las 40 teclas del Spectrum. La cruceta mueve la tecla elegida y FIRE la pulsa mientras lo mantienes. CAPS y SYM se quedan pulsadas hasta la tecla siguiente. START es ENTER.

**Menús**: ARRIBA y ABAJO eligen, FIRE o START aceptan y COIN cierra.

Galagino monta la pantalla girada (`TFT_VFLIP`). Si la imagen sale al revés, enciende con COIN pulsado y activa «ROTATE 180».

## Recreativas

| Juego | ROMs | Botones |
|---|---|---|
| Star Wars | dentro del firmware | la cruceta mueve la mira, que se queda donde la dejas; FIRE dispara; START es el botón del pulgar. COIN: moneda y START; mantenido 2 s, el otro juego (The Empire Strikes Back, si sus ROMs están en la microSD) |
| Gauntlet | microSD | cruceta en 8 direcciones, FIRE dispara, START magia; COIN: moneda y START |
| Indiana Jones | microSD | cruceta, FIRE látigo, START salto; COIN: moneda y START |
| Road Runner | microSD | cruceta (a fondo), FIRE / START saltan; COIN: moneda y START |

Las ROMs de Gauntlet, Indiana Jones y Road Runner no caben en el primer MB de la flash. Van en la microSD: `roms/gauntlet.zip`, `roms/indytemp.zip`, `roms/roadrunn.zip` y la BIOS del System 1, `roms/atarisy1.zip` (los sets de MAME). En el primer arranque se copian a la flash, lo que tarda hasta un minuto («PREPARING THE ROMS»), y después ya no hace falta la tarjeta. START + FIRE también echan moneda y pulsan START.

## Compilar

```sh
./build_galagino.sh                  # dist/spectrum48_galagino_full.bin (en 0x0) y _app_0x10000.bin
./build_galagino.sh starwars         # Star Wars, con las ROMs de roms/starwars/ dentro (tools/regen.sh starwars)
ROMS=external ./build_galagino.sh gauntlet indytemp roadrunn   # ROMs desde la microSD
LCD=st7789 ./build_galagino.sh       # pantalla ST7789
idf.py -B build/galagino-zx48 -DBOARD=galagino -DGAME=spectrum48 build
esptool.py --chip esp32 write_flash 0x0 dist/spectrum48_galagino_full.bin
```

La ROM del Spectrum va dentro del firmware si está en `roms/spectrum48/` al compilar (`tools/regen.sh spectrum48`). Si no está, se lee de la microSD.

## Estado

- Compila, y en QEMU (ESP32) da las mismas huellas de imagen y sonido que el CYD, a 50 fps.
- La pantalla, los botones, el DAC y la microSD no se pueden emular: falta probarlo en el montaje real.
- Star Wars da en QEMU las mismas huellas de imagen que el del CYD. Gauntlet, Indiana Jones y Road Runner compilan, pero no se han podido probar en QEMU porque leen sus ROMs de la microSD.
- Solo el Spectrum tiene los menús adaptados a botones. Las demás máquinas del CYD se pueden compilar con `-DBOARD=galagino` (no están probadas), pero sus frontends esperan el táctil para las zonas de las recreativas y los menús de los otros ordenadores. Allí solo valen la cruceta, FIRE, START (como el Nunchuk) y COIN (como BOOT).
