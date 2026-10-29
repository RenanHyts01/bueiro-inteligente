// Nó de campo (Heltec WiFi LoRa 32 V2, SX1276), sem Wi-Fi: lê os 3 ultrassônicos e a turbidez igual ao sensor/sensor.ino
// e a cada 1 s manda um pacote LoRa pro gateway com a média das leituras válidas de cada sensor desde o último pacote:
//   BI,<cm0>,<cm1>,<cm2>,<turbV>,<eco0><eco1><eco2>,<trig0><trig1><trig2>   ex.: BI,33.1,,12.0,1.80,011,111
// (contrato fixo com o servidor: cm com 1 casa, vazio se nenhuma leitura válida; turbidez em volts com 2 casas;
// eco/trig = nível do pino, 0 ou 1). Imprime cada pacote na serial USB (115200).

#include <RadioLib.h>

// Rádio: TEM QUE SER IGUAL no nó e no gateway (gateway/gateway.ino), senão um não ouve o outro.
const float FREQ_MHZ = 915.0;   // Brasil
const float BANDA_KHZ = 125.0;
const int SF = 7;
const int CR = 5;               // 4/5
const int SYNC_WORD = 0x12;     // privado (0x34 é LoRaWAN)
const int PREAMBULO = 8;
// Só do nó: SX1276 vai até 20 dBm (PA_BOOST). Com os dois na mesma mesa, potência alta pode saturar o gateway.
const int POTENCIA_DBM = 17;

// LoRa do V2: NSS 18, SCK 5, MOSI 27, MISO 19 (SPI padrão da variante), RST 14, DIO0 26, DIO1 35.
SX1276 radio = new Module(18, 26, 14, 35);

// Pinos livres no Heltec V2, fora do LoRa (5, 18, 19, 27, 14, 26, 34, 35) e do OLED (4, 15, 16). ECHO só em pino
// com pull-up interno (34–39 não têm): sensor desligado lê HIGH fixo e dá "sem leitura" em vez de ruído.
const int N = 3;
const int TRIG[N] = {33, 23, 13};
const int ECHO[N] = {32, 22, 17};

// Turbidez (ST100 em 3V3, OUT direto no 36). Manda volts; a página converte em %.
const int TURBIDEZ = 36;
const float TURB_DIVISOR = 1.0;  // sensor em 5V: divisor 10k (série) + 20k (pro GND) e 1.5

// Calibração: velocidade do som em cm/µs (0.0343 a 20 °C; +0.00006 por °C acima).
const float SOM_CM_POR_US = 0.0343;

float ultimaTurb = NAN;
// Nível de cada pino com pull-up: 1 = nada ligado (ou entrada do sensor), 0 = algo puxando pra GND
// (é o que o ECHO do sensor faz em repouso). Ajuda a achar o fio certo.
int nivelEco[N] = {1, 1, 1}, nivelTrig[N] = {1, 1, 1};
float somaCm[N];  // soma e contagem das leituras válidas desde o último pacote
int contaCm[N];

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < N; i++) pinMode(ECHO[i], INPUT_PULLUP);  // pull-up: fio solto lê HIGH fixo em vez de ruído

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

  if (s == N - 1) ultimaTurb = analogReadMilliVolts(TURBIDEZ) * TURB_DIVISOR / 1000;  // fim da volta
  s = (s + 1) % N;

  // Pacote a cada 1 s, entre uma medida e outra: o transmit() bloqueia ~50 ms (SF7) e nunca cai no meio de um pulseIn.
  static unsigned long ultimoPacote = 0;
  if (millis() - ultimoPacote < 1000) return;
  ultimoPacote = millis();

  String p = "BI";
  for (int i = 0; i < N; i++) {
    p += ',';
    if (contaCm[i]) p += String(somaCm[i] / contaCm[i], 1);
    somaCm[i] = 0;
    contaCm[i] = 0;
  }
  p += "," + String(ultimaTurb, 2) + "," + nivelEco[0] + nivelEco[1] + nivelEco[2] + "," + nivelTrig[0] + nivelTrig[1] + nivelTrig[2];

  int st = radio.transmit(p);
  if (st == RADIOLIB_ERR_NONE) Serial.println(p);
  else Serial.printf("%s (falhou, código %d)\n", p.c_str(), st);
}
