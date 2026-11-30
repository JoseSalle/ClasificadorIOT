// Prueba SOLO de la cámara OV3660 (sin pantallas ni backend) – versión Arduino IDE.
// IMPORTANTE: deja bootloader.bin en esta misma carpeta (corrige el "XMC flash startup fail").
// Herramientas: ESP32S3 Dev Module, Flash Size 16MB, Flash Mode DIO 80MHz, PSRAM OPI PSRAM.
// 1) Revisa la PSRAM e inicia la cámara con la misma configuración que el firmware (src/camara.cpp).
// 2) Toma 5 fotos seguidas y muestra tamaño, resolución, tiempo y si el JPEG está completo.
// 3) Cada vez que presionas el botón (GPIO 14) toma otra foto.
// 4) Si VER_EN_NAVEGADOR es 1, se conecta al Wi-Fi y puedes ver la foto en http://<ip>/
//    (pon 0 para probar la cámara sin Wi-Fi).
#include "esp_camera.h"

#define VER_EN_NAVEGADOR 1

#if VER_EN_NAVEGADOR
#include <WiFi.h>
#include <WebServer.h>
const char *WIFI_SSID = "TU_RED";          // <-- cambia esto
const char *WIFI_PASSWORD = "TU_CONTRASENA"; // <-- y esto
WebServer servidor(80);
#endif

// Pines de la cámara (ESP32-S3 N16R8 CAM, Freenove / GOOUUU), igual que firmware/include/pines.h
#define CAM_PIN_PWDN  -1
#define CAM_PIN_RESET -1
#define CAM_PIN_XCLK  15
#define CAM_PIN_SIOD  4
#define CAM_PIN_SIOC  5
#define CAM_PIN_D0    11
#define CAM_PIN_D1    9
#define CAM_PIN_D2    8
#define CAM_PIN_D3    10
#define CAM_PIN_D4    12
#define CAM_PIN_D5    18
#define CAM_PIN_D6    17
#define CAM_PIN_D7    16
#define CAM_PIN_VSYNC 6
#define CAM_PIN_HREF  7
#define CAM_PIN_PCLK  13
#define PIN_BOTON     14

int fotosBien = 0, fotosMal = 0;

bool iniciarCamara() {
  camera_config_t c = {};
  c.pin_pwdn = CAM_PIN_PWDN;
  c.pin_reset = CAM_PIN_RESET;
  c.pin_xclk = CAM_PIN_XCLK;
  c.pin_sccb_sda = CAM_PIN_SIOD;
  c.pin_sccb_scl = CAM_PIN_SIOC;
  c.pin_d0 = CAM_PIN_D0;
  c.pin_d1 = CAM_PIN_D1;
  c.pin_d2 = CAM_PIN_D2;
  c.pin_d3 = CAM_PIN_D3;
  c.pin_d4 = CAM_PIN_D4;
  c.pin_d5 = CAM_PIN_D5;
  c.pin_d6 = CAM_PIN_D6;
  c.pin_d7 = CAM_PIN_D7;
  c.pin_vsync = CAM_PIN_VSYNC;
  c.pin_href = CAM_PIN_HREF;
  c.pin_pclk = CAM_PIN_PCLK;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;  // 640x480, igual que el firmware
  c.jpeg_quality = 12;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("   !! esp_camera_init fallo: 0x%X (%s)\n", err, esp_err_to_name(err));
    if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_CAMERA_NOT_DETECTED)
      Serial.println("   La camara no contesta: revisa el flex (bien metido y con la traba cerrada).");
    else if (err == ESP_ERR_NO_MEM)
      Serial.println("   Sin memoria: activa la PSRAM en Herramientas > PSRAM > OPI PSRAM.");
    return false;
  }

  sensor_t *s = esp_camera_sensor_get();
  Serial.printf("   Sensor PID: 0x%04X %s\n", s->id.PID, s->id.PID == OV3660_PID ? "= OV3660 OK" : "(no es OV3660)");
  if (s->id.PID == OV3660_PID) {  // mismos ajustes que el firmware
    s->set_vflip(s, 1);
    s->set_brightness(s, 1);
    s->set_saturation(s, -2);
  }
  return true;
}

// Toma una foto y muestra sus datos. Devuelve true si el JPEG salió completo.
bool tomarFoto(int numero) {
  uint32_t t0 = millis();
  camera_fb_t *fb = esp_camera_fb_get();
  uint32_t ms = millis() - t0;
  if (!fb) {
    Serial.printf("   Foto %d: !! no llego ningun cuadro (esp_camera_fb_get devolvio NULL)\n", numero);
    fotosMal++;
    return false;
  }
  bool inicioOk = fb->len > 4 && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
  bool finOk = fb->len > 4 && fb->buf[fb->len - 2] == 0xFF && fb->buf[fb->len - 1] == 0xD9;
  bool ok = inicioOk && finOk;
  Serial.printf("   Foto %d: %ux%u, %u bytes (%.1f KB), %lu ms, JPEG %s\n", numero, (unsigned)fb->width, (unsigned)fb->height,
                (unsigned)fb->len, fb->len / 1024.0, (unsigned long)ms, ok ? "OK" : (inicioOk ? "CORTADO (falta el final)" : "INVALIDO"));
  esp_camera_fb_return(fb);
  ok ? fotosBien++ : fotosMal++;
  return ok;
}

#if VER_EN_NAVEGADOR
void paginaInicio() {
  servidor.send(200, "text/html",
                "<!doctype html><meta name=viewport content='width=device-width'>"
                "<title>Prueba camara</title><body style='font-family:sans-serif;text-align:center'>"
                "<h2>Prueba de camara OV3660</h2>"
                "<img id=f src='/foto' style='max-width:100%;border:1px solid #999'><br><br>"
                "<button onclick=\"f.src='/foto?'+Date.now()\" style='font-size:20px'>Tomar otra foto</button>"
                "</body>");
}

void enviarFoto() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    servidor.send(500, "text/plain", "No se pudo tomar la foto");
    Serial.println("   Navegador: !! no se pudo tomar la foto");
    fotosMal++;
    return;
  }
  servidor.setContentLength(fb->len);
  servidor.sendHeader("Cache-Control", "no-store");
  servidor.send(200, "image/jpeg", "");
  servidor.client().write(fb->buf, fb->len);
  Serial.printf("   Navegador: foto enviada (%u bytes)\n", (unsigned)fb->len);
  esp_camera_fb_return(fb);
  fotosBien++;
}

void iniciarWifi() {
  Serial.printf("\n4) Conectando a \"%s\"...\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(250);
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("   !! No conecto al Wi-Fi. La prueba sigue solo con el boton y el monitor.");
    return;
  }
  servidor.on("/", paginaInicio);
  servidor.on("/foto", enviarFoto);
  servidor.begin();
  Serial.printf("   Conectado. Abre en tu celular o compu (misma red): http://%s/\n", WiFi.localIP().toString().c_str());
}
#endif

void setup() {
  Serial.begin(115200);
  delay(1500);
  pinMode(PIN_BOTON, INPUT_PULLUP);
  Serial.println("\n=========== Prueba solo de camara ===========");

  Serial.printf("1) PSRAM: %s (%lu KB libres)\n", psramFound() ? "OK" : "!! NO ENCONTRADA",
                (unsigned long)(ESP.getFreePsram() / 1024));

  Serial.println("2) Iniciando camara...");
  if (!iniciarCamara()) {
    Serial.println("   Prueba detenida. Corrige y presiona RESET.");
    while (true) delay(1000);
  }

  Serial.println("3) Tomando 5 fotos seguidas:");
  for (int i = 1; i <= 5; i++) {
    tomarFoto(i);
    delay(300);
  }
  Serial.printf("   Resultado: %d de 5 bien\n", fotosBien);

#if VER_EN_NAVEGADOR
  iniciarWifi();
#endif
  Serial.println("\nPresiona el boton (GPIO 14) para tomar otra foto.");
}

void loop() {
  static int numero = 5;
  if (digitalRead(PIN_BOTON) == LOW) {
    delay(50);
    if (digitalRead(PIN_BOTON) == LOW) {
      tomarFoto(++numero);
      Serial.printf("   Total: %d bien, %d mal\n", fotosBien, fotosMal);
      while (digitalRead(PIN_BOTON) == LOW) delay(10);
    }
  }
#if VER_EN_NAVEGADOR
  servidor.handleClient();
#endif
  delay(5);
}
