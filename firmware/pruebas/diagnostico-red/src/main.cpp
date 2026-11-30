// Diagnóstico de red del ClasificadorIOT.
// El firmware dice "Sin conexion" (http=-1) aunque el Wi-Fi está conectado: la conexión con Render
// falla antes del cifrado. Esta prueba revisa cada paso por separado para saber cuál falla:
//   1) Datos de la red (IP, puerta de enlace, DNS)
//   2) DNS: ¿puede encontrar la IP de Render?
//   3) Internet: ¿hay salida a internet o un portal cautivo?
//   4) TCP: ¿puede abrir el puerto 443 de Render?
//   5) TLS: ¿funciona la conexión segura con los certificados del firmware?
//   6) GET /health como lo hace el firmware
// Si falla el DNS, repite todo con DNS públicos (8.8.8.8 y 1.1.1.1) para ver si eso lo arregla.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "../../../include/secrets.h"
#include "../../../include/certificados.h"

String host;
int fallas = 0;

void resultado(bool ok, const char *que, const String &detalle = "") {
  Serial.printf("   [%s] %s %s\n", ok ? " OK " : "FALLA", que, detalle.c_str());
  if (!ok) fallas++;
}

String hostDe(const String &url) {
  int i = url.indexOf("://");
  String h = url.substring(i < 0 ? 0 : i + 3);
  int j = h.indexOf('/');
  return j < 0 ? h : h.substring(0, j);
}

bool conectarWifi() {
  Serial.printf("Conectando a \"%s\"...\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  WiFi.setTxPower(WIFI_POWER_11dBm);  // igual que el firmware
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(200);
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFi.setSleep(false);
  return true;
}

void datosRed() {
  Serial.println("\n1) Datos de la red");
  Serial.printf("   IP: %s  puerta de enlace: %s  mascara: %s\n", WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(), WiFi.subnetMask().toString().c_str());
  Serial.printf("   DNS 1: %s  DNS 2: %s\n", WiFi.dnsIP(0).toString().c_str(), WiFi.dnsIP(1).toString().c_str());
  Serial.printf("   Senal: %d dBm  canal: %d\n", WiFi.RSSI(), WiFi.channel());
  if (WiFi.dnsIP(0) == IPAddress(0, 0, 0, 0)) Serial.println("   !! El router no dio servidor DNS");
}

// Corre los pasos 2 a 6. Devuelve true si el DNS de Render funcionó.
bool pruebas() {
  Serial.println("\n2) DNS");
  IPAddress ipRender, ipGoogle;
  bool dnsRender = WiFi.hostByName(host.c_str(), ipRender) == 1 && ipRender != IPAddress(0, 0, 0, 0);
  resultado(dnsRender, host.c_str(), dnsRender ? "-> " + ipRender.toString() : "no se pudo resolver");
  bool dnsGoogle = WiFi.hostByName("www.google.com", ipGoogle) == 1 && ipGoogle != IPAddress(0, 0, 0, 0);
  resultado(dnsGoogle, "www.google.com", dnsGoogle ? "-> " + ipGoogle.toString() : "no se pudo resolver");

  Serial.println("\n3) Internet");
  {
    WiFiClient tcp;
    bool ok = tcp.connect(IPAddress(1, 1, 1, 1), 443, 8000);
    resultado(ok, "TCP a 1.1.1.1:443 (sin DNS)", ok ? "" : "no hay salida a internet o la red la bloquea");
    tcp.stop();
  }
  {
    HTTPClient http;
    WiFiClient cli;
    int codigo = -999;
    if (http.begin(cli, "http://connectivitycheck.gstatic.com/generate_204")) {
      http.setConnectTimeout(8000);
      http.setTimeout(8000);
      codigo = http.GET();
      http.end();
    }
    String d = "http=" + String(codigo);
    if (codigo == 200 || codigo == 302 || codigo == 301) d += "  !! PORTAL CAUTIVO: la red pide iniciar sesion en el navegador";
    resultado(codigo == 204, "Prueba de conectividad de Google (espera 204)", d);
  }

  Serial.println("\n4) TCP a Render");
  {
    WiFiClient tcp;
    bool ok = tcp.connect(host.c_str(), 443, 8000);
    resultado(ok, (host + ":443").c_str(), ok ? "" : "no abre el puerto (bloqueo de la red o DNS)");
    tcp.stop();
  }

  Serial.println("\n5) TLS (conexion segura)");
  {
    WiFiClientSecure tls;
    tls.setInsecure();  // solo para comparar: sin revisar el certificado
    bool ok = tls.connect(host.c_str(), 443);
    char err[128] = "";
    tls.lastError(err, sizeof(err));
    resultado(ok, "TLS sin validar certificado", ok ? "" : err);
    tls.stop();
  }
  {
    WiFiClientSecure tls;
    tls.setCACert(RAICES_GOOGLE_PEM);  // como el firmware
    bool ok = tls.connect(host.c_str(), 443);
    char err[128] = "";
    tls.lastError(err, sizeof(err));
    resultado(ok, "TLS con los certificados del firmware", ok ? "" : err);
    tls.stop();
  }

  Serial.println("\n6) GET /health (como el firmware)");
  {
    String url = BACKEND_URL;
    url.replace("/api/clasificar", "/health");
    WiFiClientSecure tls;
    tls.setCACert(RAICES_GOOGLE_PEM);
    HTTPClient http;
    http.setConnectTimeout(60000);
    http.setTimeout(60000);
    int codigo = -999;
    String cuerpo;
    uint32_t t0 = millis();
    if (http.begin(tls, url)) {
      codigo = http.GET();
      if (codigo > 0) cuerpo = http.getString();
      http.end();
    }
    String d = "http=" + String(codigo) + " en " + String(millis() - t0) + " ms " + cuerpo;
    if (codigo < 0) {
      char err[128] = "";
      tls.lastError(err, sizeof(err));
      d += String(" (") + HTTPClient::errorToString(codigo) + " | TLS: " + err + ")";
    }
    resultado(codigo == 200, url.c_str(), d);
  }
  return dnsRender;
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n=========== Diagnostico de red ===========");
  host = hostDe(BACKEND_URL);

  if (!conectarWifi()) {
    Serial.println("!! No conecto al Wi-Fi: revisa WIFI_SSID y WIFI_PASSWORD en secrets.h (red de 2.4 GHz).");
    return;
  }
  datosRed();
  bool dnsOk = pruebas();

  if (!dnsOk) {
    Serial.println("\n========== Repitiendo con DNS publicos (8.8.8.8 y 1.1.1.1) ==========");
    WiFi.config(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(), IPAddress(8, 8, 8, 8), IPAddress(1, 1, 1, 1));
    delay(500);
    datosRed();
    int antes = fallas;
    pruebas();
    if (fallas == antes) Serial.println("\n>> Con DNS publicos SI funciona: el problema es el DNS de tu red.");
  }

  Serial.printf("\n=========== Fin: %d falla(s). Copia todo desde \"Diagnostico de red\". ===========\n", fallas);
}

void loop() {}
