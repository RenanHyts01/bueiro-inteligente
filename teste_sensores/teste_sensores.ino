// Teste de bancada: lê ultrassom (HC-SR04 / JSN-SR04T), laser (VL53L0X) e turbidez, e mostra no OLED
// do Heltec e na serial USB (115200), ~4 vezes por segundo. Sem Wi-Fi, só pra confirmar a fiação.
// Bibliotecas (Library Manager): "VL53L0X" da Pololu e "ESP8266 and ESP32 OLED driver for SSD1306 displays".

#include <Wire.h>
#include <VL53L0X.h>
#include <SSD1306Wire.h>

// Heltec V2: 33/32 livres (mesmos do sensor.ino). I2C em 23/22 porque o SDA padrão do core (21) é o Vext
// da placa e 4/15 é o barramento do OLED. 36 é ADC1 (ADC2 não funciona com Wi-Fi ligado).
const int TRIG = 33, ECHO = 32;
const int SDA_LASER = 23, SCL_LASER = 22;
const int TURBIDEZ = 36;

// Calibração
const float SOM_CM_POR_US = 0.0343;  // 20 °C; +0.00006 por °C acima
const float DIVISOR = 1.0;           // turbidez ST100 em 3V3: OUT direto no pino. Se alimentar em 5V, use divisor 10k+20k e 1.5
const int LASER_OFFSET_MM = 0;       // ajuste se o laser ler sempre X mm a mais/menos que a régua
// Turvação em %: meça de novo e troque se mudar o sensor, a alimentação ou o divisor.
// ponytail: escala linear entre 2 pontos; NTU de verdade só calibrando com amostras de turbidez conhecida
const float V_LIMPA = 1.80;          // água clara = 0%
const float V_OPACO = 0.14;          // sensor tampado = 100% (0,14 V é o mínimo que o ADC do ESP32 lê)

VL53L0X laser;
bool laserOk = false;
SSD1306Wire oled(0x3c, SDA_OLED, SCL_OLED, GEOMETRY_128_64, I2C_TWO);  // 2º barramento: o 1º é do laser

void setup() {
  Serial.begin(115200);
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);

  // OLED do Heltec V2: alimentado pelo Vext (LOW = ligado) e precisa de um pulso no reset
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW);
  pinMode(RST_OLED, OUTPUT);
  digitalWrite(RST_OLED, LOW);
  delay(20);
  digitalWrite(RST_OLED, HIGH);
  oled.init();
  oled.flipScreenVertically();
  oled.setFont(ArialMT_Plain_16);

  Wire.begin(SDA_LASER, SCL_LASER);
  laser.setTimeout(500);
  laserOk = laser.init();
  if (laserOk) laser.startContinuous(100);
  else Serial.println("VL53L0X não respondeu: confira SDA=23, SCL=22, VIN=3V3 e GND");
}

void loop() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(20);  // 10 µs basta pro HC-SR04; o JSN-SR04T precisa de mais
  digitalWrite(TRIG, LOW);
  unsigned long us = pulseIn(ECHO, HIGH, 30000);  // timeout ≈ 5 m

  char ult[20], las[20], tur[20];
  if (us) snprintf(ult, sizeof ult, "Ult: %.1f cm", us * SOM_CM_POR_US / 2);
  else snprintf(ult, sizeof ult, "Ult: ----");

  int mm = laserOk ? laser.readRangeContinuousMillimeters() : 0;
  if (!laserOk || laser.timeoutOccurred()) snprintf(las, sizeof las, "Laser: ----");
  else if (mm >= 8190) snprintf(las, sizeof las, "Laser: fora");  // 8190/8191 = nada na frente (alcance ~1,2 m)
  else snprintf(las, sizeof las, "Laser: %.1f cm", (mm + LASER_OFFSET_MM) / 10.0);

  // Volts na saída do sensor: mais alto = água mais limpa
  float v = analogReadMilliVolts(TURBIDEZ) * DIVISOR / 1000;
  float turv = constrain((V_LIMPA - v) / (V_LIMPA - V_OPACO) * 100, 0, 100);
  snprintf(tur, sizeof tur, "Turv: %.0f%% %.2fV", turv, v);

  Serial.printf("%s | %s | %s\n", ult, las, tur);
  oled.clear();
  oled.drawString(0, 0, ult);
  oled.drawString(0, 22, las);
  oled.drawString(0, 44, tur);
  oled.display();

  delay(250);  // > 60 ms entre pulsos do ultrassom, senão pega eco fantasma
}
