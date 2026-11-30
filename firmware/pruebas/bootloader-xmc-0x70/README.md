# Bootloader corregido para la flash XMC 0x207018

Las placas ESP32-S3 N16R8 clon que traen la flash XMC **XM25QH128C / XM25QH128AHIG**
(`esptool flash_id` → `Manufacturer: 20`, `Device: 7018`) se quedan reiniciando con:

```
E (31) bootloader_flash: XMC flash startup fail
E (31) boot.esp32s3: failed when running XMC startup flow, reboot!
```

## Causa

El bootloader de ESP-IDF 5.5 (el que usa arduino-esp32 3.3.x) revisa la flash contra
una lista de modelos XMC (`is_xmc_chip_strict()`): solo acepta los modelos 0x40, 0x41 y 0x50.
Este chip es el modelo 0x70, así que el bootloader lo rechaza y reinicia. La flash está bien:
esptool la lee y escribe sin problema. Reporte: espressif/esp-idf#18947 (Espressif no lo va a corregir).

## Qué cambia

Solo `is_xmc_chip_strict()` en `components/bootloader_support/bootloader_flash/src/bootloader_flash.c`:
se agrega el modelo 0x70 con el mismo rango de capacidad que la familia 0x41 (ver `esp-idf-v5.5-xmc-0x70.patch`).

- Base: ESP-IDF `release/v5.5` commit `a45de8cc`, el mismo que usa arduino-esp32 3.3.13.
- Configuración: la oficial del esp32-arduino-lib-builder para el bootloader `dio_80m` de ESP32-S3
  (`defconfig.common`, `esp32s3`, `debug_default`, `dio`, `80m`, `qio_ram`).
- Encabezado: DIO, 80 MHz, 16 MB (igual que lo arma Arduino IDE con "DIO 80MHz" y "16MB").
- SHA-256 en `SHA256.txt`.

## Uso en Arduino IDE

1. Copia `bootloader.bin` en la misma carpeta que el `.ino` del sketch.
   Arduino-ESP32 lo usa automáticamente en vez del suyo.
2. Herramientas → Flash Mode: **DIO 80MHz**, Flash Size: **16MB**, PSRAM: **OPI PSRAM**.
3. Sube normal. Cada sketch que se suba a una de estas placas necesita su `bootloader.bin` al lado.
