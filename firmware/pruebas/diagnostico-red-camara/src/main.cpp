// Diagnóstico: ¿la cámara encendida rompe la conexión con Render?
// diagnostico-red salió todo OK sin cámara, pero el firmware (con la cámara encendida) da "Sin conexion".
// Esta prueba usa las MISMAS funciones del firmware y compara:
//   Fase A: Wi-Fi y /health SIN cámara.
//   Fase B: cámara ENCENDIDA → /health → foto → clasificarFoto() (lo mismo que hace el botón).
//   Fase C: misma foto, cámara APAGADA → /health → clasificarFoto().
//   Fase D: cámara ENCENDIDA otra vez con el Wi-Fi a potencia normal (el firmware la baja a 11 dBm).
#include <Arduino.h>
#include <WiFi.h>
// Estas librerías se incluyen aquí para que PlatformIO las encuentre (las usan los .cpp del firmware).
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "esp_camera.h"
#include "esp_heap_caps.h"
#include "../../../src/camara.cpp"            // código real del firmware
#include "../../../src/clasificador_api.cpp"  // código real del firmware

uint8_t *copia = nullptr;  // la foto guardada en PSRAM para mandarla con la cámara apagada
size_t copiaLen = 0;

void memoria() {
  Serial.printf("   RAM interna libre: %u (bloque max %u) | PSRAM libre: %u | senal: %d dBm\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)ESP.getFreePsram(),
                WiFi.RSSI());
}

bool health() {
  uint32_t t0 = millis();
  bool ok = despertarServidor(60000);
  Serial.printf("   [%s] GET /health (%u ms)\n", ok ? " OK " : "FALLA", (unsigned)(millis() - t0));
  return ok;
}

bool clasificar(const uint8_t *jpg, size_t len) {
  Respuesta r = clasificarFoto(jpg, len);
  bool ok = r.estado == Estado::CLASIFICADO || r.estado == Estado::NO_CLASIFICABLE;
  Serial.printf("   [%s] POST foto %u bytes -> %s http=%d \"%s\" %s (%u ms)\n", ok ? " OK " : "FALLA",
                (unsigned)len, nombreEstado(r.estado), r.http, r.mensaje.c_str(), r.categoria.c_str(),
                (unsigned)r.total_ms);
  return ok;
}

// Toma una foto con la cámara encendida, la manda y guarda una copia.
bool fotoYClasificar() {
  camera_fb_t *fb = tomarFoto();  // del firmware: enciende el reloj, toma la foto y lo apaga
  if (!fb) {
    Serial.println("   [FALLA] la camara no entrego foto");
    return false;
  }
  if (!copia) {
    copia = (uint8_t *)ps_malloc(fb->len);
    if (copia) {
      memcpy(copia, fb->buf, fb->len);
      copiaLen = fb->len;
    }
  }
  bool ok = clasificar(fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return ok;
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=========== Diagnostico red + camara ===========");

  Serial.println("\nFase A: Wi-Fi y servidor SIN camara");
  if (!conectarWifi()) {
    Serial.println("   !! No conecto al Wi-Fi");
    return;
  }
  memoria();
  bool a = health();

  Serial.println("\nFase B: camara ENCENDIDA (como en el firmware)");
  if (!iniciarCamara()) {
    Serial.println("   !! La camara no inicio; no se puede seguir");
    return;
  }
  delay(500);
  memoria();
  bool b1 = health();
  bool b2 = fotoYClasificar();

  Serial.println("\nFase C: la misma foto con la camara APAGADA");
  esp_camera_deinit();
  delay(500);
  memoria();
  bool c1 = health();
  bool c2 = copia ? clasificar(copia, copiaLen) : false;
  if (!copia) Serial.println("   (no hubo foto que mandar)");

  Serial.println("\nFase D: camara ENCENDIDA con Wi-Fi a potencia normal (19.5 dBm)");
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
  bool d1 = false, d2 = false;
  if (iniciarCamara()) {
    delay(500);
    memoria();
    d1 = health();
    d2 = fotoYClasificar();
  } else {
    Serial.println("   !! La camara no reinicio");
  }

  Serial.println("\n=========== Resumen ===========");
  Serial.printf("   A sin camara:           health %s\n", a ? "OK" : "FALLA");
  Serial.printf("   B camara encendida:     health %s, foto %s\n", b1 ? "OK" : "FALLA", b2 ? "OK" : "FALLA");
  Serial.printf("   C camara apagada:       health %s, foto %s\n", c1 ? "OK" : "FALLA", c2 ? "OK" : "FALLA");
  Serial.printf("   D encendida + 19.5 dBm: health %s, foto %s\n", d1 ? "OK" : "FALLA", d2 ? "OK" : "FALLA");
  Serial.println("Copia todo desde \"Diagnostico red + camara\".");
}

void loop() {}
