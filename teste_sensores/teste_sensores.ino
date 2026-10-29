// Teste de bancada: lê ultrassom (HC-SR04 / JSN-SR04T), laser (VL53L0X) e turbidez, e imprime
// uma linha por segundo na serial USB (115200). Sem Wi-Fi, só pra confirmar a fiação.
// Biblioteca: "VL53L0X" da Pololu (Library Manager).

#include <Wire.h>
#include <VL53L0X.h>

// Heltec V2: 33/32 livres (mesmos do sensor.ino). I2C em 23/22 porque o SDA padrão do core (21) é o Vext
// da placa e 4/15 é o barramento do OLED. 36 é ADC1 (ADC2 não funciona com Wi-Fi ligado).
const int TRIG = 33, ECHO = 32;
const int SDA_LASER = 23, SCL_LASER = 22;
const int TURBIDEZ = 36;

// Calibração
const float SOM_CM_POR_US = 0.0343;  // 20 °C; +0.00006 por °C acima
const float DIVISOR = 1.5;           // divisor 10k (série) + 20k (pro GND): 4,5 V do sensor -> 3,0 V no pino
const int LASER_OFFSET_MM = 0;       // ajuste se o laser ler sempre X mm a mais/menos que a régua

VL53L0X laser;
bool laserOk = false;

void setup() {
  Serial.begin(115200);
  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);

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

  Serial.print("ultrassom: ");
  if (us) Serial.printf("%6.1f cm", us * SOM_CM_POR_US / 2);
  else Serial.print("  ----   ");

  Serial.print(" | laser: ");
  int mm = laserOk ? laser.readRangeContinuousMillimeters() : 0;
  if (!laserOk || laser.timeoutOccurred()) Serial.print("  ----   ");
  else if (mm >= 8190) Serial.print("fora alc.");  // 8190/8191 = nada na frente (alcance ~1,2 m)
  else Serial.printf("%6.1f cm", (mm + LASER_OFFSET_MM) / 10.0);

  // Volts na saída do sensor: mais alto = água mais limpa (~4,2 V em água limpa, cai com sujeira)
  Serial.printf(" | turbidez: %.2f V\n", analogReadMilliVolts(TURBIDEZ) * DIVISOR / 1000);

  delay(1000);
}
