// Gateway (Heltec WiFi LoRa 32 V4, ESP32-S3 + SX1262) no Wi-Fi: recebe os pacotes LoRa "BI,..." e "PI,..." (pinos) do no_sensor e faz
// POST de cada um em http://<SERVIDOR>/leituras (text/plain), com RSSI e SNR no fim:
//   BI,33.1,,12.0,1.80,011,111,-87,9.5
// O servidor responde 204. Imprime cada pacote, RSSI/SNR e o status HTTP na serial (115200).
// O V4 não tem conversor USB-serial (é USB nativo): pra ver a serial, Tools > USB CDC On Boot: Enabled
// (arduino-cli: --fqbn esp32:esp32:heltec_wifi_lora_32_V4:CDCOnBoot=cdc).

#include <WiFi.h>
#include <HTTPClient.h>
#include <RadioLib.h>
#include "secrets.h"  // WIFI_SSID, WIFI_SENHA, SERVIDOR e TOKEN — fora do git

// Rádio: TEM QUE SER IGUAL no nó (no_sensor/no_sensor.ino) e no gateway, senão um não ouve o outro.
const float FREQ_MHZ = 915.0;   // Brasil
const float BANDA_KHZ = 125.0;
const int SF = 7;
const int CR = 5;               // 4/5
const int SYNC_WORD = 0x12;     // privado (0x34 é LoRaWAN)
const int PREAMBULO = 8;

// Pinos do SX1262 no V4 (iguais ao V3): NSS 8, SCK 9, MOSI 10, MISO 11 (SPI padrão da variante), RST 12, BUSY 13,
// DIO1 14. TCXO de 1.8 V no DIO3; DIO2 chaveia TX/RX do front-end (RadioLib já liga setDio2AsRfSwitch no begin).
// Fontes: variants/heltec_wifi_lora_32_V4/pins_arduino.h do core esp32 3.3.12; Heltec_ESP32 src/driver/board-config.h;
// Meshtastic variants/esp32s3/heltec_v4/variant.h e src/mesh/LoRaFEMInterface.cpp (commit ee48094, ago/2026).
SX1262 radio = new Module(8, 14, 12, 13);

// Front-end (FEM) do V4: o SX1262 não ouve nada se o FEM estiver desligado. Há duas revisões:
//   V4.2 = GC1109:   GPIO7 alimenta (LDO do VFEM), GPIO2 = CSD (liga), GPIO46 = CPS (PA cheio/bypass, só importa em TX)
//   V4.3 = KCT8103L: GPIO7 alimenta, GPIO2 = CSD (liga), GPIO5 = CTX em RX (LOW = LNA ligado, HIGH = bypass)
// Gateway só recebe, então serve pras duas: 7 e 2 em HIGH, 46 e 5 em LOW.
// ponytail: não detecta a revisão (Meshtastic lê o GPIO2 como entrada: HIGH = KCT8103L); 5 e 46 parecem livres na
// revisão que não os usa, mas não confirmei no esquemático. Se o nó estiver a ~1 m e não receber, teste o 5 em HIGH
// (LNA em bypass — a Heltec deixa o LNA desligado por padrão; LNA + sinal forte pode saturar).
const int FEM_POWER = 7, FEM_CSD = 2, FEM_CPS = 46, FEM_CTX = 5;

volatile bool chegou = false;
void IRAM_ATTR aoReceber() { chegou = true; }  // ISR: só marca; o loop lê o rádio e faz o POST

void setup() {
  Serial.begin(115200);

  pinMode(Vext, OUTPUT);  // GPIO36, ativo em LOW. Meshtastic diz que alimenta OLED e "antenna boost" (talvez herança do V3)
  digitalWrite(Vext, LOW);
  pinMode(FEM_POWER, OUTPUT);
  digitalWrite(FEM_POWER, HIGH);
  delay(5);  // rail do FEM subir (Meshtastic usa 5 ms)
  pinMode(FEM_CSD, OUTPUT);
  digitalWrite(FEM_CSD, HIGH);
  pinMode(FEM_CPS, OUTPUT);
  digitalWrite(FEM_CPS, LOW);
  pinMode(FEM_CTX, OUTPUT);
  digitalWrite(FEM_CTX, LOW);

  radio.tcxoVoltage = 1.8;
  ConfigLoRa_t cfg;
  cfg.frequency = FREQ_MHZ;
  cfg.bandwidth = BANDA_KHZ;
  cfg.spreadingFactor = SF;
  cfg.codingRate = CR;
  cfg.syncWord = SYNC_WORD;
  cfg.preambleLength = PREAMBULO;
  int st = radio.begin(cfg);
  if (st == RADIOLIB_ERR_NONE) st = radio.setCRC(true);
  radio.setPacketReceivedAction(aoReceber);
  if (st == RADIOLIB_ERR_NONE) st = radio.startReceive();  // contínuo: continua ouvindo depois de cada pacote
  if (st != RADIOLIB_ERR_NONE) Serial.printf("LoRa falhou (código %d); -706/-707 = TCXO errado\n", st);

  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Wi-Fi ok (%s); POST em http://%s/leituras\n", WiFi.localIP().toString().c_str(), SERVIDOR);
  } else {
    // status 1 = rede não encontrada (5 GHz? nome errado); 4 ou 6 = geralmente senha errada
    Serial.printf("Wi-Fi não conectou (status %d); tento de novo a cada 30 s. Redes 2.4 GHz visíveis:\n", WiFi.status());
    WiFi.disconnect();  // o scan falha enquanto ainda está tentando conectar
    for (int i = 0, n = WiFi.scanNetworks(); i < n; i++) Serial.printf("  '%s' (%d dBm)\n", WiFi.SSID(i).c_str(), (int)WiFi.RSSI(i));
  }
}

void loop() {
  // Cão de guarda do Wi-Fi: a reconexão automática do core desiste em alguns erros (e após o
  // disconnect do setup), ex.: roteador que volta depois do ESP32 numa queda de luz.
  static unsigned long semWifi = 0;
  if (WiFi.status() == WL_CONNECTED) semWifi = millis();
  else if (millis() - semWifi > 30000) { semWifi = millis(); WiFi.reconnect(); }

  if (!chegou) return;
  chegou = false;

  String pacote;
  int st = radio.readData(pacote);
  if (st != RADIOLIB_ERR_NONE) { Serial.printf("pacote com erro (código %d; -7 = CRC)\n", st); return; }
  if (!pacote.startsWith("BI,") && !pacote.startsWith("PI,")) return;  // outro rádio na mesma frequência

  String corpo = pacote + "," + String(lroundf(radio.getRSSI())) + "," + String(radio.getSNR(), 1);

  // Timeout curto: a 1 pacote/s, um POST travado faria perder o próximo.
  HTTPClient http;
  http.setConnectTimeout(1000);
  http.setTimeout(1000);
  http.begin("http://" SERVIDOR "/leituras");
  http.addHeader("Content-Type", "text/plain");
  http.addHeader("X-Token", TOKEN);  // sem ele o servidor responde 401
  int status = http.POST(corpo);  // negativo = erro de rede (servidor fora, IP errado, sem Wi-Fi)
  http.end();

  Serial.printf("%s | HTTP %d\n", corpo.c_str(), status);
}
