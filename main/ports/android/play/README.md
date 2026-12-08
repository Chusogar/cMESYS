# cMESYS en Google Play

## Los bundles

```sh
PLAY=1 main/ports/android/build_apk.sh       # dist/play/<máquina>.aab (ordenadores y consolas)
PLAY=1 main/ports/android/build_arcade.sh    # dist/play/arcade.aab
```

- Llevan Android 15 (`targetSdkVersion 35`), arm64-v8a y x86_64 y páginas de 16 KB.
- Nunca llevan ROMs dentro: Play no admite ROMs con derechos. Cada app las importa desde su menú.
- Las pantallas que no son a pantalla completa respetan las barras del sistema (`EdgeInsets.java`).
- Se firman con la clave de subida `build/android/upload.jks`. Su contraseña está en `build/android/upload.pass`, y ambos se crean la primera vez.
- Guarda los dos ficheros: Play reconoce las subidas de cada app por esa clave. Puedes usar otra clave con `CMESYS_UPLOAD_KEYSTORE` y `CMESYS_UPLOAD_PASS`.
- Antes de subir, puedes comprobarlos con bundletool (de Google): `java -jar bundletool.jar validate --bundle dist/play/ql.aab`.

## Publicar

1. En la [Play Console](https://play.google.com/console), crea una app por paquete:
   - `com.chusogar.cmesys.arcade`
   - `com.chusogar.cmesys.<máquina>`: ql, zxspec, cpc, c64, msx, lynx, amiga, atarist, apple2, apple2gs, macplus, macii, specnext, samcoupe, exelv y cada consola.

   Rellena la ficha de cada una: nombre, descripción, icono de 512 px, gráfico de 1024×500 y capturas. Para la política de privacidad, publica `play/privacy.html` en una URL. Completa también la clasificación de contenido, la sección «Seguridad de los datos» (no recoge datos) y el público objetivo.
2. Sube el primer bundle de cada app a mano, o con `tools/play_upload.py`. Para usar el script, invita en «Usuarios y permisos» al correo de una cuenta de servicio de Google Cloud con la API «Google Play Android Developer» activada.

   ```sh
   pip install google-api-python-client google-auth
   python3 main/ports/android/tools/play_upload.py --key clave.json --track internal
   ```

   Cada bundle queda como borrador en la pista elegida. `--status completed` lo publica.
3. En una cuenta personal nueva, Play exige una prueba cerrada con 12 testers durante 14 días antes de pasar a producción.

Cada nueva versión necesita un `versionCode` mayor: está en `app/AndroidManifest.xml.in` y en `arcade/AndroidManifest.xml`.
