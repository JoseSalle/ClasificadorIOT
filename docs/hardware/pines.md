# Pines

_Tarea 06G en Jira. Pines confirmados en el prototipo armado (28/11). En el código están en `firmware/include/pines.h`._

| Pin ESP32-S3 | Componente | Señal | Nota |
|---|---|---|---|
| GPIO 14 | Botón | Entrada | La otra pata a GND; pull-up interno (presionado = `LOW`) |
| GPIO 21 | OLED 1 (SH1106 1.3") | SDA | I²C por hardware |
| GPIO 20 | OLED 1 | SCL | Es del USB nativo: usar siempre el puerto COM |
| GPIO 41 | OLED 2 (SH1106 1.3") | SDA | I²C por software |
| GPIO 42 | OLED 2 | SCL | I²C por software |
| GPIO 15 | Cámara OV3660 | XCLK | Integrada en la placa; el firmware apaga este reloj entre fotos |
| GPIO 4 / 5 | Cámara | SIOD / SIOC (SCCB) | Integrada |
| GPIO 11, 9, 8, 10, 12, 18, 17, 16 | Cámara | D0–D7 | Integrada |
| GPIO 6 / 7 / 13 | Cámara | VSYNC / HREF / PCLK | Integrada |
| 3V3 / GND | OLED 1, OLED 2 | VCC / GND | |

No usar:
- **GPIO 35, 36 y 37:** ocupados por la PSRAM.
- **GPIO 0, 3, 45 y 46:** deciden cómo arranca la placa (el 45 fija el voltaje de la flash).
- **GPIO 19:** USB nativo.
