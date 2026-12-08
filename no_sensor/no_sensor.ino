// Nó sensor do Bueiro Inteligente. Compila em duas placas, sem mudar nada no código:
//   - ESP32 DevKit V1 (Arduino IDE: "ESP32 Dev Module"): só serial USB, sem OLED e sem LoRa (montagem do TCC);
//   - Heltec WiFi LoRa 32 V2 (Arduino IDE: "Heltec WiFi LoRa 32(V2)"): mostra também no OLED e pode usar o LoRa.
// Pinos iguais nas duas: HC-SR04 TRIG 13 (por um resistor de 1 kΩ em série), ECHO 32 (pelo divisor 1 kΩ/2 kΩ);
// ST100 OUT 36.
// Sem Wi-Fi: lê os 3 ultrassônicos igual ao sensor/sensor.ino e o
// sensor de turbidez, e a cada 1 s monta um pacote com a média das leituras válidas de cada sensor desde o último:
//   BI,<cm0>,<cm1>,<cm2>,<turbV>,<eco0><eco1><eco2>,<trig0><trig1><trig2>   ex.: BI,33.1,,12.0,1.62,011,111
// (contrato fixo com o servidor: cm com 1 casa, vazio se nenhuma leitura válida; turbidez em V com 2 casas, vazia =
// sem sensor; eco/trig = nível do pino, 0 ou 1). Imprime cada pacote numa linha da serial USB (115200), que a
// gateway/ponte_usb.py lê e repassa ao servidor; com USAR_LORA, manda também por rádio pro gateway.
// Mostra o status de cada ultrassom no OLED.
// Logo depois vai um 2º pacote com o que chega em cada pino livre da placa (aba Pinos do painel):
//   PI,36=142,...,32=3290A,22=S   mV (só pino com ADC) + A (algo segura em 3V3), B (segura em GND) ou S (solto);
//   34–39 não têm pull interno, então vão só com mV.
// Bibliotecas (só na Heltec V2): RadioLib e "ESP8266 and ESP32 OLED driver for SSD1306 displays".
// No DevKit V1 não precisa instalar nenhuma biblioteca.

// PLACA_HELTEC = 1 na Heltec V2 (OLED e rádio SX1276); 0 no DevKit V1 ou outro ESP32 genérico.
#if defined(WIFI_LoRa_32_V2) || defined(ARDUINO_HELTEC_WIFI_LORA_32_V2)
#define PLACA_HELTEC 1
#include <RadioLib.h>
#include <SSD1306Wire.h>
#endif
#ifndef PLACA_HELTEC
#define PLACA_HELTEC 0
#endif

// false: protótipo ligado ao computador pelo cabo USB, os pacotes só saem pela serial (ponte_usb.py).
// true: manda também por LoRa pro gateway (gateway/gateway.ino), como no protótipo de campo. Só vale na Heltec V2.
const bool USAR_LORA = false;

// Rádio: TEM QUE SER IGUAL no nó e no gateway (gateway/gateway.ino), senão um não ouve o outro.
const float FREQ_MHZ = 915.0;   // Brasil
const float BANDA_KHZ = 125.0;
const int SF = 7;
const int CR = 5;               // 4/5
const int SYNC_WORD = 0x12;     // privado (0x34 é LoRaWAN)
const int PREAMBULO = 8;
// Só do nó: SX1276 vai até 20 dBm (PA_BOOST). Com os dois na mesma mesa, potência alta pode saturar o gateway.
const int POTENCIA_DBM = 17;

#if PLACA_HELTEC
// LoRa do V2: NSS 18, SCK 5, MOSI 27, MISO 19 (SPI padrão da variante), RST 14, DIO0 26, DIO1 35.
SX1276 radio = new Module(18, 26, 14, 35);
SSD1306Wire oled(0x3c, SDA_OLED, SCL_OLED, GEOMETRY_128_64);  // OLED da placa: 4/15, reset 16
#endif

// Pinos livres no Heltec V2, fora do LoRa (5, 18, 19, 27, 14, 26, 34, 35) e do OLED (4, 15, 16). ECHO só em pino
// com pull-up interno (34–39 não têm): sensor desligado lê HIGH fixo e dá "sem leitura" em vez de ruído.
const int N = 3;
// Ultrassom 1 com TRIG no 13: no teste de 07/12/2026 o caminho pelo 33 não chegou ao sensor; o 3º ficou com o 33.
const int TRIG[N] = {13, 23, 33};
const int ECHO[N] = {32, 22, 17};

// Turbidez: ST100 em 3V3, OUT direto no 36 (ADC1, funciona com o rádio ligado). Sem o sensor ligado, ponha
// TEM_TURBIDEZ = false e o campo vai vazio (pino solto daria um valor qualquer).
const int TURBIDEZ = 36;
const bool TEM_TURBIDEZ = true;

// Calibração: velocidade do som em cm/µs (0.0343 a 20 °C; +0.00006 por °C acima).
const float SOM_CM_POR_US = 0.0343;

// Nível de cada pino com pull-up: 1 = nada ligado (ou entrada do sensor), 0 = algo puxando pra GND
// (é o que o ECHO do sensor faz em repouso). Ajuda a achar o fio certo.
int nivelEco[N] = {1, 1, 1}, nivelTrig[N] = {1, 1, 1};
// Pinos que a varredura lê: os livres e os dos ultrassons. Fora: LoRa, OLED (4, 15, 16), Vext (21), serial (1, 3).
const int VARRE[] = {36, 37, 38, 39, 34, 32, 33, 25, 12, 13, 2, 0, 22, 23, 17};

float somaCm[N];  // soma e contagem das leituras válidas desde o último pacote
int contaCm[N];

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < N; i++) {
    pinMode(ECHO[i], INPUT_PULLUP);  // pull-up: fio solto lê HIGH fixo em vez de ruído
    pinMode(TRIG[i], OUTPUT);
    digitalWrite(TRIG[i], LOW);
  }
  analogSetPinAttenuation(TURBIDEZ, ADC_11db);  // faixa de 0 a ~3,1 V (padrão do núcleo; fica explícito)
  Serial.println("Bueiro Inteligente: no_sensor iniciado");  // a ponte ignora (não começa com BI/PI)

#if PLACA_HELTEC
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

  if (!USAR_LORA) return;
  ConfigLoRa_t cfg;
  cfg.frequency = FREQ_MHZ;
  cfg.bandwidth = BANDA_KHZ;
  cfg.spreadingFactor = SF;
  cfg.codingRate = CR;
  cfg.syncWord = SYNC_WORD;
  cfg.preambleLength = PREAMBULO;
  cfg.power = POTENCIA_DBM;
  int st = radio.begin(cfg);
  if (st == RADIOLIB_ERR_NONE) st = radio.setCRC(true);
  if (st != RADIOLIB_ERR_NONE) Serial.printf("LoRa falhou (código %d); sigo lendo os sensores\n", st);
#endif
}

// Média de 16 leituras do ADC, em volts: tira o ruído de uma leitura só.
float lerTurbidez() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(TURBIDEZ);
  return mv / 16 / 1000.0;
}

void loop() {
  // Um sensor por vez, em rodízio a cada 35 ms: cada um pulsa a cada ~105 ms (menos de 60 ms entre pulsos do mesmo
  // sensor dá eco fantasma).
  static unsigned long ultima = 0;
  static int s = 0;
  if (millis() - ultima < 35) return;
  ultima = millis();

  nivelEco[s] = digitalRead(ECHO[s]);
  pinMode(TRIG[s], INPUT_PULLUP);
  delayMicroseconds(50);
  nivelTrig[s] = digitalRead(TRIG[s]);
  pinMode(TRIG[s], OUTPUT);

  digitalWrite(TRIG[s], LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG[s], HIGH);
  delayMicroseconds(20);  // 10 µs basta pro HC-SR04; o JSN-SR04T precisa de mais
  digitalWrite(TRIG[s], LOW);

  unsigned long us = pulseIn(ECHO[s], HIGH, 30000);  // timeout ≈ 5 m
  if (us) { somaCm[s] += us * SOM_CM_POR_US / 2; contaCm[s]++; }

  s = (s + 1) % N;

  // Pacote a cada 1 s, entre uma medida e outra: o transmit() bloqueia ~50 ms (SF7) e nunca cai no meio de um pulseIn.
  static unsigned long ultimoPacote = 0;
  if (millis() - ultimoPacote < 1000) return;
  ultimoPacote = millis();

  String p = "BI";
#if PLACA_HELTEC
  oled.clear();
#endif
  for (int i = 0; i < N; i++) {
    p += ',';
    if (contaCm[i]) p += String(somaCm[i] / contaCm[i], 1);
    // OLED, uma linha por bueiro: distância, ou o que os pinos dizem (mesma leitura do Diagnóstico do painel)
#if PLACA_HELTEC
    String linha = "B" + String(i + 1) + ": ";
    if (contaCm[i]) linha += String(somaCm[i] / contaCm[i], 1) + " cm";
    else if (!nivelEco[i]) linha += "sem eco";  // ECHO puxado pra GND: sensor ligado, mas não respondeu (TRIG? 5V?)
    else linha += "sem sinal";                  // ECHO solto: fio fora do lugar ou sensor sem energia
    oled.drawString(0, i * 22, linha);
#endif
    somaCm[i] = 0;
    contaCm[i] = 0;
  }
  p += ',';
  if (TEM_TURBIDEZ) p += String(lerTurbidez(), 2);
  p += String(",") + nivelEco[0] + nivelEco[1] + nivelEco[2] + "," + nivelTrig[0] + nivelTrig[1] + nivelTrig[2];

#if PLACA_HELTEC
  oled.display();
#endif

  enviar(p);
  enviar(varrerPinos());
}

// A linha do pacote sai sozinha na serial: a ponte_usb.py repassa ao servidor toda linha que começa com BI ou PI.
void enviar(String p) {
  Serial.println(p);
#if PLACA_HELTEC
  if (!USAR_LORA) return;
  int st = radio.transmit(p);
  if (st != RADIOLIB_ERR_NONE) Serial.printf("LoRa falhou (código %d)\n", st);
#endif
}

// Cada pino sem pull (mV no ADC), depois com pull-down e com pull-up: se o nível segue o pull, nada segura o pino
// (solto); se fica igual nos dois, tem algo ligado segurando em 3V3 ou GND. Leva ~3 ms; devolve os pinos dos
// ultrassons como estavam (ECHO com pull-up, TRIG saída em LOW).
String varrerPinos() {
  String p = "PI";
  for (int pino : VARRE) {
    pinMode(pino, INPUT);
    p += "," + String(pino) + "=";
    if (digitalPinToAnalogChannel(pino) >= 0) p += analogReadMilliVolts(pino);
    if (pino < 34) {
      pinMode(pino, INPUT_PULLDOWN);
      delayMicroseconds(50);
      int baixo = digitalRead(pino);
      pinMode(pino, INPUT_PULLUP);
      delayMicroseconds(50);
      p += digitalRead(pino) != baixo ? 'S' : baixo ? 'A' : 'B';
    }
  }
  for (int i = 0; i < N; i++) {
    pinMode(ECHO[i], INPUT_PULLUP);
    pinMode(TRIG[i], OUTPUT);
    digitalWrite(TRIG[i], LOW);
  }
  return p;
}
