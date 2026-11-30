// Diagnóstico de las 2 pantallas OLED del ClasificadorIOT (Arduino IDE).
// Revisa la pantalla 2 (GPIO 41/42) y compara con la pantalla 1 (GPIO 21/20), que sí funciona:
//  1) Nivel de las líneas en reposo (detecta cable suelto, sin VCC o en corto a GND).
//  2) Busca la pantalla en 41/42 en los DOS órdenes (detecta SDA y SCL cruzados).
//  3) Dibuja un patrón en la pantalla 2 con lo que encontró.
//  4) Repite la búsqueda cada 2 s: mueve los cables y mira el monitor para encontrar falsos contactos.
// Herramientas: ESP32S3 Dev Module, Flash 16MB, Flash Mode DIO 80MHz, PSRAM OPI PSRAM.
// bootloader.bin va en esta carpeta (solo hace falta en la placa con flash XMC 7018; en las demás no estorba).
#include <Wire.h>
#include <U8g2lib.h>

#define P1_SDA 21
#define P1_SCL 20
#define P2_SDA 41
#define P2_SCL 42

// Pantalla 2 con los pines como están en el firmware y con los pines cruzados.
U8G2_SH1106_128X64_NONAME_F_SW_I2C p2Normal(U8G2_R0, P2_SCL, P2_SDA, U8X8_PIN_NONE);
U8G2_SH1106_128X64_NONAME_F_SW_I2C p2Cruzada(U8G2_R0, P2_SDA, P2_SCL, U8X8_PIN_NONE);

void reposo(int sda, int scl, const char *nombre) {
  pinMode(sda, INPUT);  // sin pull-up interno: así se ve si la pantalla trae sus resistencias y tiene VCC
  pinMode(scl, INPUT);
  delay(5);
  int a = digitalRead(sda), b = digitalRead(scl);
  Serial.printf("  %s reposo: SDA(GPIO %d)=%d  SCL(GPIO %d)=%d", nombre, sda, a, scl, b);
  if (a && b) Serial.println("  OK");
  else Serial.println("  !! en 0: cable suelto, pantalla sin VCC/GND, o linea en corto a GND");
}

// Devuelve la primera dirección encontrada (0 si nada).
uint8_t buscar(TwoWire &bus, int sda, int scl, const char *nombre) {
  bus.begin(sda, scl, 100000);
  uint8_t primera = 0;
  int n = 0;
  Serial.printf("  %s (SDA %d, SCL %d):", nombre, sda, scl);
  for (uint8_t d = 1; d < 127; d++) {
    bus.beginTransmission(d);
    if (bus.endTransmission() == 0) {
      Serial.printf(" 0x%02X", d);
      if (!primera) primera = d;
      n++;
    }
  }
  bus.end();
  if (!n) Serial.print(" nada");
  else if (n > 4) Serial.print("  !! demasiadas: SDA pegada a 0 o mal contacto");
  Serial.println();
  return n <= 4 ? primera : 0;
}

void patron(U8G2 &p, uint8_t dir, const char *texto) {
  p.setI2CAddress(dir * 2);
  p.begin();
  p.clearBuffer();
  p.drawFrame(0, 0, 128, 64);
  p.setFont(u8g2_font_6x10_tr);
  p.drawStr(4, 13, "PANTALLA 2 OK");
  p.drawStr(4, 26, texto);
  char t[20];
  snprintf(t, sizeof(t), "direccion 0x%02X", dir);
  p.drawStr(4, 39, t);
  for (int x = 4; x < 124; x += 8) p.drawBox(x, 46, 4, 14);
  p.sendBuffer();
}

void diagnostico(bool dibujar) {
  Serial.println("\n------------------------------------------");
  Serial.println("1) Lineas en reposo:");
  reposo(P1_SDA, P1_SCL, "Pantalla 1");
  reposo(P2_SDA, P2_SCL, "Pantalla 2");

  Serial.println("2) Busqueda I2C:");
  uint8_t d1 = buscar(Wire, P1_SDA, P1_SCL, "Pantalla 1");
  uint8_t dN = buscar(Wire1, P2_SDA, P2_SCL, "Pantalla 2 como en el firmware");
  uint8_t dC = buscar(Wire1, P2_SCL, P2_SDA, "Pantalla 2 con SDA/SCL cruzados");

  Serial.println("3) Conclusion:");
  if (!d1) Serial.println("  ?? La pantalla 1 tampoco responde aqui: revisa que sea la misma placa armada.");
  if (dN) {
    Serial.printf("  Pantalla 2 responde bien en 0x%02X con los pines del firmware.\n", dN);
    if (dN != 0x3C) Serial.println("  !! Pero NO esta en 0x3C (la que usa el firmware): hay que cambiar la direccion en pantallas.cpp.");
    else Serial.println("  Si aun asi no enciende con el firmware, puede ser otro modelo (SSD1306 en vez de SH1106).");
    if (dibujar) patron(p2Normal, dN, "pines 41/42 normales");
  } else if (dC) {
    Serial.printf("  !! SDA y SCL de la pantalla 2 estan CRUZADOS (responde en 0x%02X al revés).\n", dC);
    Serial.println("     Arreglo: intercambia los cables de GPIO 41 y 42 en la placa,");
    Serial.println("     o en pines.h pon OLED2_SDA 42 y OLED2_SCL 41.");
    if (dibujar) patron(p2Cruzada, dC, "SDA/SCL cruzados");
  } else {
    Serial.println("  !! La pantalla 2 no responde en ningun orden.");
    Serial.println("     - Revisa VCC a 3V3 y GND de la pantalla 2 (con multimetro si puedes).");
    Serial.println("     - Revisa que los cables vayan a GPIO 41 y 42 (no al numero de pin fisico).");
    Serial.println("     - Prueba cambiar las pantallas de lugar: si la 2 tampoco enciende en 21/20, la pantalla esta mala.");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=========== Diagnostico de pantallas ===========");
  diagnostico(true);
  Serial.println("\nRepito la busqueda cada 2 s: mueve los cables de la pantalla 2 y mira si cambia.");
}

void loop() {
  delay(2000);
  diagnostico(false);
}
