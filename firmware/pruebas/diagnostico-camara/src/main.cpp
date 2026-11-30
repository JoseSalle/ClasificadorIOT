// Diagnóstico de la cámara de la ESP32-S3 N16R8 CAM.
// Revisa: 1) que las líneas SDA/SCL de la cámara no estén en corto,
// 2) qué direcciones responden, 3) qué modelo (PID) dice ser la cámara, varias veces,
// 4) si la cámara sigue respondiendo con el Wi-Fi transmitiendo (a potencia máxima y baja).
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include "../../../include/secrets.h"

#define SIOD 4   // SDA de la cámara
#define SIOC 5   // SCL de la cámara
#define XCLK 15  // reloj que la cámara necesita para responder

bool hayDispositivo(uint8_t dir) {
  Wire.beginTransmission(dir);
  return Wire.endTransmission() == 0;
}

int leer16(uint8_t dir, uint16_t reg) {  // OV3660 / OV5640: registros de 16 bits
  Wire.beginTransmission(dir);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission() != 0) return -1;
  if (Wire.requestFrom(dir, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

int leer8(uint8_t dir, uint8_t reg) {  // OV2640: registros de 8 bits
  Wire.beginTransmission(dir);
  Wire.write(reg);
  if (Wire.endTransmission() != 0) return -1;
  if (Wire.requestFrom(dir, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

void escribir8(uint8_t dir, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(dir);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

void diagnostico() {
  Serial.println("\n=========== Diagnostico de camara ===========");

  // 1) Líneas en reposo, antes de usar el bus
  pinMode(SIOD, INPUT_PULLUP);
  pinMode(SIOC, INPUT_PULLUP);
  delay(10);
  int sda = digitalRead(SIOD), scl = digitalRead(SIOC);
  Serial.printf("1) Reposo: SDA (GPIO 4) = %d, SCL (GPIO 5) = %d\n", sda, scl);
  if (!sda || !scl) Serial.println("   !! Una linea esta en 0: hay algo conectado a GPIO 4/5 que la manda a GND, o un corto.");
  else Serial.println("   OK (deben ser 1 y 1)");

  // 2) Reloj de 20 MHz para la cámara
  if (!ledcAttach(XCLK, 20000000, 1)) Serial.println("2) !! No se pudo generar el reloj en GPIO 15");
  else {
    ledcWrite(XCLK, 1);  // 50 %
    Serial.println("2) Reloj de 20 MHz en GPIO 15: OK");
  }
  delay(50);

  // 3) Qué direcciones responden
  Wire.begin(SIOD, SIOC, 100000);
  Serial.print("3) Direcciones que responden:");
  int n = 0;
  for (uint8_t d = 1; d < 127; d++) {
    if (hayDispositivo(d)) {
      Serial.printf(" 0x%02X", d);
      n++;
    }
  }
  Serial.printf("  (%d en total)\n", n);
  if (n == 0) Serial.println("   !! Nada responde: flex mal puesto, conector dañado o cámara muerta.");
  else if (n > 5) Serial.println("   !! Responden muchas: la linea SDA esta pegada a 0 (corto o contacto malo).");
  else Serial.println("   OK. OV3660/OV5640 usan 0x3C; OV2640 usa 0x30.");

  // 4) Modelo, leído 5 veces (si cambia entre lecturas, es mal contacto)
  if (hayDispositivo(0x3C)) {
    Serial.println("4) Modelo en 0x3C (registros 0x300A/0x300B):");
    for (int i = 0; i < 5; i++) {
      int h = leer16(0x3C, 0x300A), l = leer16(0x3C, 0x300B);
      Serial.printf("   lectura %d: 0x%02X%02X", i + 1, h & 0xFF, l & 0xFF);
      if (h == 0x36 && l == 0x60) Serial.print("  = OV3660 OK");
      else if (h == 0x56 && l == 0x40) Serial.print("  = OV5640");
      else if (h < 0 || l < 0) Serial.print("  (no contesto)");
      else Serial.print("  = desconocido");
      Serial.println();
      delay(100);
    }
  }
  if (hayDispositivo(0x30)) {
    Serial.println("4) Modelo en 0x30 (OV2640, registros 0x0A/0x0B):");
    for (int i = 0; i < 5; i++) {
      escribir8(0x30, 0xFF, 0x01);  // banco de registros del sensor
      int h = leer8(0x30, 0x0A), l = leer8(0x30, 0x0B);
      Serial.printf("   lectura %d: 0x%02X%02X%s\n", i + 1, h & 0xFF, l & 0xFF, h == 0x26 ? "  = OV2640 OK" : "  = desconocido");
      delay(100);
    }
  }
  Wire.end();
  ledcDetach(XCLK);
  Serial.println("=============================================");
  Serial.println("Presiona el boton (GPIO 14) o RESET para repetir.");
}

// Lee el modelo 20 veces mientras el Wi-Fi transmite, para ver si el Wi-Fi tumba la cámara.
void pruebaConWifi(wifi_power_t potencia, const char *nombre) {
  Serial.printf("\n5) Con Wi-Fi encendido a %s:\n", nombre);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  WiFi.setTxPower(potencia);
  WiFi.setSleep(false);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(200);
  Serial.printf("   Wi-Fi: %s\n", WiFi.status() == WL_CONNECTED ? "conectado" : "NO conecto (igual transmite al buscar)");

  ledcAttach(XCLK, 20000000, 1);
  ledcWrite(XCLK, 1);
  delay(50);
  Wire.begin(SIOD, SIOC, 100000);
  int bien = 0;
  for (int i = 0; i < 20; i++) {
    WiFi.scanNetworks(true);  // obliga al Wi-Fi a transmitir mientras se lee la cámara
    int h = leer16(0x3C, 0x300A), l = leer16(0x3C, 0x300B);
    if (h == 0x36 && l == 0x60) bien++;
    delay(50);
  }
  Serial.printf("   Lecturas correctas del OV3660: %d de 20\n", bien);
  Wire.end();
  ledcDetach(XCLK);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(500);
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  pinMode(14, INPUT_PULLUP);
  diagnostico();
  pruebaConWifi(WIFI_POWER_19_5dBm, "potencia maxima (19.5 dBm)");
  pruebaConWifi(WIFI_POWER_11dBm, "potencia baja (11 dBm)");
  Serial.println("\nSi sin Wi-Fi sale 5 de 5 OK pero con Wi-Fi fallan lecturas: es la alimentacion o el ruido del Wi-Fi.");
}

void loop() {
  if (digitalRead(14) == LOW) {
    delay(50);
    if (digitalRead(14) == LOW) {
      diagnostico();
      while (digitalRead(14) == LOW) delay(10);
    }
  }
  delay(10);
}
