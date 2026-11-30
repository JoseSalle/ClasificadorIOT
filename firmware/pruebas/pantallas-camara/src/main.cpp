// Prueba de hardware ClasificadorIOT
// - Pantalla 1 (SH1106 1.3", I2C por hardware): vista previa en vivo de la cámara
// - Pantalla 2 (SH1106 1.3", I2C por software): estado, contador de fotos y botón
// - Botón: toma una foto JPEG VGA y muestra tamaño y tiempo
// Placa: ESP32-S3 N16R8 CAM (pinout tipo Freenove / ESP32-S3-EYE)

#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include "esp_camera.h"

// 1 = vista previa en vivo en la pantalla 1. Si no compila, ponlo en 0:
// la cámara, el botón y las fotos se prueban igual, solo sin la imagen en vivo.
#define VISTA_PREVIA 1
#if VISTA_PREVIA
#include "img_converters.h"
#endif

// ---------------- Pines ----------------
// Pantalla 1: Wire (puerto I2C 0)
#define P1_SDA 21
#define P1_SCL 20
// Pantalla 2: I2C por software. La ESP32-S3 solo tiene 2 puertos I2C:
// el 0 es de la pantalla 1 y el 1 lo usa la cámara (SCCB), así que no se usa Wire1.
#define P2_SDA 41
#define P2_SCL 42
// Botón: una pata al GPIO 14, la pata diagonal a GND
#define PIN_BOTON 14

// Cámara OV3660 (fijos de la placa, no se conectan)
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  15
#define SIOD_GPIO_NUM   4
#define SIOC_GPIO_NUM   5
#define Y9_GPIO_NUM    16
#define Y8_GPIO_NUM    17
#define Y7_GPIO_NUM    18
#define Y6_GPIO_NUM    12
#define Y5_GPIO_NUM    10
#define Y4_GPIO_NUM     8
#define Y3_GPIO_NUM     9
#define Y2_GPIO_NUM    11
#define VSYNC_GPIO_NUM  6
#define HREF_GPIO_NUM   7
#define PCLK_GPIO_NUM  13

#define TAM_MAX_FOTO (300 * 1024)  // límite del contrato

U8G2_SH1106_128X64_NONAME_F_HW_I2C pantalla1(U8G2_R0, U8X8_PIN_NONE, P1_SCL, P1_SDA);
U8G2_SH1106_128X64_NONAME_F_SW_I2C pantalla2(U8G2_R0, P2_SCL, P2_SDA, U8X8_PIN_NONE);

bool camaraOk = false;
esp_err_t errorCamara = ESP_OK;
uint16_t pidSensor = 0;
uint32_t fotos = 0;
size_t ultimoTam = 0;
uint32_t ultimoMs = 0;
float fps = 0;
uint32_t congeladoHasta = 0;
bool pantalla2Pendiente = true;

// ---------------- I2C ----------------
int escanearI2C(TwoWire &bus, const char *nombre) {
  int n = 0;
  Serial.printf("Buscando en %s...\n", nombre);
  for (uint8_t dir = 1; dir < 127; dir++) {
    bus.beginTransmission(dir);
    if (bus.endTransmission() == 0) {
      Serial.printf("  encontrado 0x%02X%s\n", dir, dir == 0x3C ? " (pantalla)" : "");
      n++;
    }
  }
  if (n == 0) Serial.println("  nada. Revisa VCC a 3V3, GND, SDA y SCL.");
  return n;
}

void patronPrueba(U8G2 &p, const char *titulo, const char *detalle) {
  p.clearBuffer();
  p.drawFrame(0, 0, 128, 64);
  p.setFont(u8g2_font_6x10_tr);
  p.drawStr(4, 13, titulo);
  p.drawStr(4, 26, detalle);
  for (int x = 4; x < 124; x += 8) p.drawBox(x, 36, 4, 24);  // barras: revisa píxeles muertos
  p.sendBuffer();
}

// ---------------- Cámara ----------------
esp_err_t iniciarCamara() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;
  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.sccb_i2c_port = 1;
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;  // 640x480, la que se mandará al servidor
  c.jpeg_quality = 12;           // 0-63, menor = mejor calidad y más KB
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) return err;

  sensor_t *s = esp_camera_sensor_get();
  pidSensor = s->id.PID;
  if (pidSensor == OV3660_PID) {  // mismos ajustes que el ejemplo oficial
    s->set_vflip(s, 1);
    s->set_brightness(s, 1);
    s->set_saturation(s, -2);
  }
  return ESP_OK;
}

// Vista previa: el JPEG se decodifica a 1/8 (640x480 -> 80x60) y se pasa a grises
#define PREV_W 80
#define PREV_H 60
uint8_t gris[PREV_W * PREV_H];

#if VISTA_PREVIA
uint8_t rgb565[PREV_W * PREV_H * 2];
int ordenBytes = -1;  // -1 = sin detectar, 0 = byte bajo primero, 1 = byte alto primero

static inline uint8_t lumaDe565(uint8_t a, uint8_t b) {
  uint16_t c = ((uint16_t)a << 8) | b;
  uint8_t r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, bl = (c & 0x1F) << 3;
  return (r + 2 * g + bl) >> 2;
}

void rgb565AGris(int orden) {
  for (int i = 0; i < PREV_W * PREV_H; i++) {
    uint8_t b0 = rgb565[2 * i], b1 = rgb565[2 * i + 1];
    gris[i] = orden ? lumaDe565(b0, b1) : lumaDe565(b1, b0);
  }
}

// El orden de bytes del RGB565 cambia entre versiones de la librería:
// se prueban los dos y se queda el que da la imagen más suave.
uint32_t rugosidad() {
  uint32_t suma = 0;
  for (int y = 0; y < PREV_H; y++)
    for (int x = 1; x < PREV_W; x++) suma += abs(gris[y * PREV_W + x] - gris[y * PREV_W + x - 1]);
  return suma;
}

bool decodificarPreview(camera_fb_t *fb) {
  if (!jpg2rgb565(fb->buf, fb->len, rgb565, JPG_SCALE_8X)) return false;
  if (ordenBytes < 0) {
    rgb565AGris(0);
    uint32_t r0 = rugosidad();
    rgb565AGris(1);
    uint32_t r1 = rugosidad();
    ordenBytes = r1 < r0 ? 1 : 0;
    Serial.printf("Vista previa: orden de bytes %d\n", ordenBytes);
  }
  rgb565AGris(ordenBytes);
  return true;
}
#else
bool decodificarPreview(camera_fb_t *) { return false; }
#endif

// Tramado Bayer con autocontraste para que la imagen se vea en la OLED monocromática
void dibujarPreview(U8G2 &p, int ox, int oy) {
  static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  uint8_t mn = 255, mx = 0;
  for (int i = 0; i < PREV_W * PREV_H; i++) {
    if (gris[i] < mn) mn = gris[i];
    if (gris[i] > mx) mx = gris[i];
  }
  int rango = mx - mn;
  if (rango < 16) rango = 16;
  for (int y = 0; y < PREV_H; y++) {
    for (int x = 0; x < PREV_W; x++) {
      int v = (gris[y * PREV_W + x] - mn) * 255 / rango;
      if (v > bayer[y & 3][x & 3] * 16 + 8) p.drawPixel(ox + x, oy + y);
    }
  }
}

// ---------------- Pantallas ----------------
void mostrarPreview() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return;
  bool ok = decodificarPreview(fb);
  size_t kb = fb->len / 1024;
  esp_camera_fb_return(fb);

  static uint32_t cuadros = 0, tFps = millis();
  cuadros++;
  if (millis() - tFps >= 1000) {
    fps = cuadros * 1000.0f / (millis() - tFps);
    cuadros = 0;
    tFps = millis();
  }

  char txt[16];
  pantalla1.clearBuffer();
  pantalla1.setFont(u8g2_font_6x10_tr);
  if (ok) dibujarPreview(pantalla1, 0, 2);
  else pantalla1.drawStr(4, 34, "sin vista");
  pantalla1.drawStr(84, 10, "CAMARA");
  snprintf(txt, sizeof(txt), "%.1f fps", fps);
  pantalla1.drawStr(84, 24, txt);
  snprintf(txt, sizeof(txt), "%u KB", (unsigned)kb);
  pantalla1.drawStr(84, 38, txt);
  pantalla1.drawStr(84, 52, "Boton:");
  pantalla1.drawStr(84, 62, " foto");
  pantalla1.sendBuffer();
}

void actualizarPantalla2() {
  char txt[24];
  pantalla2.clearBuffer();
  pantalla2.setFont(u8g2_font_6x10_tr);
  pantalla2.drawStr(0, 9, "PANTALLA 2  (sw I2C)");
  pantalla2.drawHLine(0, 12, 128);
  if (camaraOk) snprintf(txt, sizeof(txt), "Camara: OK %04X", pidSensor);
  else snprintf(txt, sizeof(txt), "Camara: ERR 0x%X", (unsigned)errorCamara);
  pantalla2.drawStr(0, 24, txt);
  snprintf(txt, sizeof(txt), "PSRAM: %u KB", (unsigned)(ESP.getFreePsram() / 1024));
  pantalla2.drawStr(0, 35, txt);
  snprintf(txt, sizeof(txt), "Fotos: %u", (unsigned)fotos);
  pantalla2.drawStr(0, 46, txt);
  if (fotos) snprintf(txt, sizeof(txt), "Ultima: %uKB %ums", (unsigned)(ultimoTam / 1024), (unsigned)ultimoMs);
  else snprintf(txt, sizeof(txt), "Presiona el boton");
  pantalla2.drawStr(0, 57, txt);
  if (digitalRead(PIN_BOTON) == LOW) pantalla2.drawBox(120, 0, 8, 8);  // indicador del botón
  pantalla2.sendBuffer();
}

// ---------------- Botón ----------------
bool botonPresionado() {
  static bool anterior = HIGH, estable = HIGH;
  static uint32_t tCambio = 0;
  bool lectura = digitalRead(PIN_BOTON);
  if (lectura != anterior) {
    anterior = lectura;
    tCambio = millis();
  }
  if (millis() - tCambio > 30 && lectura != estable) {
    estable = lectura;
    pantalla2Pendiente = true;
    return estable == LOW;
  }
  return false;
}

void tomarFoto() {
  if (!camaraOk) {
    Serial.println("Boton OK, pero la camara no inicio.");
    return;
  }
  esp_camera_fb_return(esp_camera_fb_get());  // descarta el cuadro que ya estaba en cola
  uint32_t t0 = millis();
  camera_fb_t *fb = esp_camera_fb_get();
  uint32_t t = millis() - t0;
  if (!fb) {
    Serial.println("ERROR: esp_camera_fb_get() devolvio NULL");
    return;
  }
  bool esJpeg = fb->len > 4 && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8 &&
                fb->buf[fb->len - 2] == 0xFF && fb->buf[fb->len - 1] == 0xD9;
  fotos++;
  ultimoTam = fb->len;
  ultimoMs = t;
  Serial.printf("Foto #%u: %ux%u, %u bytes (%.1f KB), %u ms, JPEG %s, %s\n", (unsigned)fotos,
                fb->width, fb->height, (unsigned)fb->len, fb->len / 1024.0f, (unsigned)t,
                esJpeg ? "valido" : "INVALIDO", fb->len <= TAM_MAX_FOTO ? "cabe en 300 KB" : "PASA DE 300 KB");

  bool ok = decodificarPreview(fb);
  esp_camera_fb_return(fb);

  char txt[16];
  pantalla1.clearBuffer();
  if (ok) dibujarPreview(pantalla1, 0, 2);
  pantalla1.setFont(u8g2_font_6x10_tr);
  snprintf(txt, sizeof(txt), "FOTO #%u", (unsigned)fotos);
  pantalla1.drawStr(82, 10, txt);
  snprintf(txt, sizeof(txt), "%u KB", (unsigned)(ultimoTam / 1024));
  pantalla1.drawStr(84, 24, txt);
  snprintf(txt, sizeof(txt), "%u ms", (unsigned)t);
  pantalla1.drawStr(84, 38, txt);
  pantalla1.drawStr(84, 52, esJpeg ? "JPEG OK" : "JPEG MAL");
  pantalla1.sendBuffer();
  congeladoHasta = millis() + 2500;
  pantalla2Pendiente = true;
}

// ---------------- Programa ----------------
void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=== Prueba ClasificadorIOT: pantallas + camara + boton ===");
  Serial.printf("PSRAM: %s, %u KB\n", psramFound() ? "si" : "NO", (unsigned)(ESP.getPsramSize() / 1024));
  if (!psramFound()) Serial.println("  Sin PSRAM la camara no arranca: revisa memory_type = qio_opi.");

  pinMode(PIN_BOTON, INPUT_PULLUP);

  // Bus 1 por hardware
  Wire.begin(P1_SDA, P1_SCL, 400000);
  escanearI2C(Wire, "bus 1 (SDA 21, SCL 20)");
  // Bus 2: se escanea con Wire1 y se libera, porque el puerto 1 es de la cámara
  Wire1.begin(P2_SDA, P2_SCL, 100000);
  escanearI2C(Wire1, "bus 2 (SDA 41, SCL 42)");
  Wire1.end();
  pinMode(P2_SDA, INPUT);
  pinMode(P2_SCL, INPUT);

  pantalla1.begin();
  pantalla2.begin();
  patronPrueba(pantalla1, "PANTALLA 1", "hw I2C  SDA21 SCL20");
  patronPrueba(pantalla2, "PANTALLA 2", "sw I2C  SDA41 SCL42");
  Serial.println("Patron de prueba en las dos pantallas (2 s)");
  delay(2000);

  errorCamara = iniciarCamara();
  camaraOk = errorCamara == ESP_OK;
  if (camaraOk) {
    Serial.printf("Camara OK, sensor PID 0x%04X%s\n", pidSensor, pidSensor == OV3660_PID ? " (OV3660)" : "");
  } else {
    Serial.printf("ERROR camara 0x%X\n", (unsigned)errorCamara);
    Serial.println("  Revisa: flex de la camara bien metido y con el seguro cerrado,");
    Serial.println("  PSRAM activa y que nada este conectado a los GPIO 4-13 y 15-18.");
    pantalla1.clearBuffer();
    pantalla1.setFont(u8g2_font_6x10_tr);
    pantalla1.drawStr(0, 12, "ERROR DE CAMARA");
    char txt[20];
    snprintf(txt, sizeof(txt), "codigo 0x%X", (unsigned)errorCamara);
    pantalla1.drawStr(0, 28, txt);
    pantalla1.drawStr(0, 44, "Ver monitor serie");
    pantalla1.sendBuffer();
  }
  Serial.println("Listo. Presiona el boton para tomar una foto.");
}

void loop() {
  if (botonPresionado()) tomarFoto();

  if (camaraOk && millis() > congeladoHasta) mostrarPreview();

  static uint32_t tP2 = 0;
  if (pantalla2Pendiente || millis() - tP2 > 1000) {
    actualizarPantalla2();
    pantalla2Pendiente = false;
    tP2 = millis();
  }
  delay(5);
}
