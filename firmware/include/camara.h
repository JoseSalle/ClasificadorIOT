#pragma once
#include "esp_camera.h"

// Inicia la OV3660 en JPEG y la deja con el reloj apagado. Devuelve false si la cámara no responde.
bool iniciarCamara();

// En el ESP32-S3 el reloj de la cámara (XCLK) sigue corriendo siempre, incluso tras esp_camera_deinit(),
// y degrada el Wi-Fi hasta que las conexiones HTTPS fallan ("Sin conexion"). Bug abierto:
// https://github.com/espressif/esp32-camera/issues/869. Por eso el reloj se deja apagado y
// solo se enciende para tomar la foto.
void relojCamara(bool encendido);

// Enciende el reloj, descarta los cuadros viejos (y los del reajuste de exposición), toma la foto
// y vuelve a apagar el reloj antes de que se mande. La foto sigue válida hasta esp_camera_fb_return().
// Devuelve nullptr si la cámara no entregó foto.
camera_fb_t *tomarFoto();
