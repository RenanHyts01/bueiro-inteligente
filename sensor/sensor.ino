// Lê o sensor ultrassônico (HC-SR04 / JSN-SR04T) e publica a distância em cm via Wi-Fi:
// http://bueiro.local abre o gráfico; /estado devolve a última leitura e o nível dos pinos;
// /historico devolve a média por minuto das últimas 24 h.
// Também imprime cada leitura na serial USB (115200) pra depurar.

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "secrets.h"  // WIFI_SSID e WIFI_SENHA — fora do git
#include "pagina.h"   // PAGINA: o HTML do gráfico

// Pinos livres no Heltec V2. No TTGO LoRa32 V2.1 (e Heltec V1) 33/32 são DIO1/DIO2 do LoRa: troque. Heltec V3 (ESP32-S3): use 47 e 48.
const int TRIG = 33;
const int ECHO = 32;

// Calibração: velocidade do som em cm/µs (0.0343 a 20 °C; +0.00006 por °C acima).
const float SOM_CM_POR_US = 0.0343;

WebServer server(80);
float ultimaCm = NAN;
// Nível de cada pino com pull-up: 1 = nada ligado (ou entrada do sensor), 0 = algo puxando pra GND
// (é o que o ECHO do sensor faz em repouso). A página usa isso pra ajudar a achar o fio certo.
int nivelEco = 1, nivelTrig = 1;

// Histórico: média da distância por minuto, últimas 24 h (1440 × 4 bytes ≈ 6 KB de RAM), em fila circular.
// Sem relógio: /historico diz há quantos segundos o último minuto fechou e a página põe o horário (funciona sem internet).
// ponytail: só em RAM, some ao reiniciar; grave em LittleFS se precisar sobreviver a queda de energia.
const int HIST_N = 1440;
const unsigned long HIST_MS = 60000;
float hist[HIST_N];
int histQtd = 0, histFim = 0;   // histFim = próxima posição a escrever
unsigned long histInicio = 0;   // millis() em que o minuto atual começou
float somaCm = 0;
int contaCm = 0;

void setup() {
  Serial.begin(115200);
  pinMode(ECHO, INPUT_PULLUP);  // pull-up: fio solto lê HIGH fixo em vez de ruído

  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  MDNS.begin("bueiro");  // fora do if: passa a responder sozinho quando o Wi-Fi conectar, mesmo mais tarde
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Abra http://bueiro.local ou http://%s\n", WiFi.localIP().toString().c_str());
  } else {
    // status 1 = rede não encontrada (5 GHz? nome errado); 4 ou 6 = geralmente senha errada
    Serial.printf("Wi-Fi não conectou (status %d); tento de novo a cada 30 s. Redes 2.4 GHz visíveis:\n", WiFi.status());
    WiFi.disconnect();  // o scan falha enquanto ainda está tentando conectar
    for (int i = 0, n = WiFi.scanNetworks(); i < n; i++) Serial.printf("  '%s' (%d dBm)\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i));
  }

  server.on("/", [] { server.send(200, "text/html", PAGINA); });
  server.on("/estado", [] {
    String cm = isnan(ultimaCm) ? "null" : String(ultimaCm, 1);
    server.sendHeader("Access-Control-Allow-Origin", "*");  // deixa a página de outro ESP32 ler este sensor
    server.send(200, "application/json", "{\"cm\":" + cm + ",\"eco\":" + nivelEco + ",\"trig\":" + nivelTrig + "}");
  });
  server.on("/historico", [] {  // {"intervalo":60,"idade":s,"cm":[mais antigo … mais novo]}; null = minuto sem leitura
    String json;
    json.reserve(histQtd * 6 + 64);
    json = "{\"intervalo\":" + String(HIST_MS / 1000) + ",\"idade\":" + String((millis() - histInicio) / 1000) + ",\"cm\":[";
    for (int i = 0; i < histQtd; i++) {
      float v = hist[(histFim - histQtd + i + HIST_N) % HIST_N];
      if (i) json += ',';
      json += isnan(v) ? String("null") : String(v, 1);
    }
    json += "]}";
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(200, "application/json", json);
  });
  server.begin();
}

void loop() {
  server.handleClient();

  // Cão de guarda do Wi-Fi: a reconexão automática do core desiste em alguns erros (e após o
  // disconnect do setup), ex.: roteador que volta depois do ESP32 numa queda de luz.
  static unsigned long semWifi = 0;
  if (WiFi.status() == WL_CONNECTED) semWifi = millis();
  else if (millis() - semWifi > 30000) { semWifi = millis(); WiFi.reconnect(); }

  static unsigned long ultima = 0;
  if (millis() - ultima < 100) return;  // ~10 leituras/s; menos de 60 ms entre pulsos dá eco fantasma
  ultima = millis();

  nivelEco = digitalRead(ECHO);
  pinMode(TRIG, INPUT_PULLUP);
  delayMicroseconds(50);
  nivelTrig = digitalRead(TRIG);
  pinMode(TRIG, OUTPUT);

  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(20);  // 10 µs basta pro HC-SR04; o JSN-SR04T precisa de mais
  digitalWrite(TRIG, LOW);

  unsigned long us = pulseIn(ECHO, HIGH, 30000);  // timeout ≈ 5 m
  ultimaCm = us ? us * SOM_CM_POR_US / 2 : NAN;
  if (isnan(ultimaCm)) Serial.println("sem leitura");
  else Serial.println(ultimaCm, 1);

  if (!isnan(ultimaCm)) { somaCm += ultimaCm; contaCm++; }
  if (millis() - histInicio >= HIST_MS) {  // fecha o minuto
    histInicio += HIST_MS;
    hist[histFim] = contaCm ? somaCm / contaCm : NAN;
    histFim = (histFim + 1) % HIST_N;
    if (histQtd < HIST_N) histQtd++;
    somaCm = 0;
    contaCm = 0;
  }
}
