// Lê 3 sensores ultrassônicos (HC-SR04 / JSN-SR04T), um por bueiro, e o de turbidez, e publica via Wi-Fi:
// http://bueiro.local abre o gráfico; /estado?s=N devolve a última leitura do ultrassom N (0, 1 ou 2), os volts da
// turbidez e o nível dos pinos; /historico?s=N devolve a média por minuto das últimas 24 h; /info devolve chip,
// Wi-Fi, memória e tempo ligado. Sem ?s= vale o 0 (página antiga continua funcionando).
// Também imprime as leituras na serial USB (115200) pra depurar.

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "secrets.h"  // WIFI_SSID e WIFI_SENHA — fora do git
#include "pagina.h"   // PAGINA: o HTML do gráfico

// Pinos livres no Heltec V2, fora do LoRa (5, 18, 19, 27, 14, 26, 34, 35) e do OLED (4, 15, 16). ECHO só em pino
// com pull-up interno (34–39 não têm): sensor desligado lê HIGH fixo e dá "sem leitura" em vez de ruído.
// No TTGO LoRa32 V2.1 (e Heltec V1) 33/32 são DIO1/DIO2 do LoRa: troque. Heltec V3 (ESP32-S3): outros pinos.
const int N = 3;
const int TRIG[N] = {33, 23, 13};
const int ECHO[N] = {32, 22, 17};

// Turbidez (ST100 em 3V3, OUT direto no 36: ADC1, funciona com Wi-Fi ligado). Manda volts; a página converte em %.
const int TURBIDEZ = 36;
const float TURB_DIVISOR = 1.0;  // sensor em 5V: divisor 10k (série) + 20k (pro GND) e 1.5

// Calibração: velocidade do som em cm/µs (0.0343 a 20 °C; +0.00006 por °C acima).
const float SOM_CM_POR_US = 0.0343;

WebServer server(80);
float ultimaCm[N] = {NAN, NAN, NAN}, ultimaTurb = NAN;
// Nível de cada pino com pull-up: 1 = nada ligado (ou entrada do sensor), 0 = algo puxando pra GND
// (é o que o ECHO do sensor faz em repouso). A página usa isso pra ajudar a achar o fio certo.
int nivelEco[N] = {1, 1, 1}, nivelTrig[N] = {1, 1, 1};

// Histórico: média da distância por minuto, últimas 24 h, por sensor (3 × 1440 × 4 bytes ≈ 17 KB de RAM), em fila circular.
// Sem relógio: /historico diz há quantos segundos o último minuto fechou e a página põe o horário (funciona sem internet).
// ponytail: só em RAM, some ao reiniciar; grave em LittleFS se precisar sobreviver a queda de energia.
const int HIST_N = 1440;
const unsigned long HIST_MS = 60000;
float hist[N][HIST_N];
int histQtd = 0, histFim = 0;   // histFim = próxima posição a escrever (igual pros 3: os minutos fecham juntos)
unsigned long histInicio = 0;   // millis() em que o minuto atual começou
float somaCm[N];
int contaCm[N];

int canal() { return constrain(server.arg("s").toInt(), 0, N - 1); }  // ?s= da URL; vazio ou lixo vira 0

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < N; i++) pinMode(ECHO[i], INPUT_PULLUP);  // pull-up: fio solto lê HIGH fixo em vez de ruído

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
    int s = canal();
    String cm = isnan(ultimaCm[s]) ? "null" : String(ultimaCm[s], 1);
    server.sendHeader("Access-Control-Allow-Origin", "*");  // deixa a página de outro ESP32 ler este sensor
    server.send(200, "application/json", "{\"cm\":" + cm + ",\"turb\":" + String(ultimaTurb, 2) + ",\"eco\":" + nivelEco[s] +
                ",\"trig\":" + nivelTrig[s] + ",\"pinoEco\":" + ECHO[s] + ",\"pinoTrig\":" + TRIG[s] + "}");
  });
  server.on("/info", [] {  // dados do próprio ESP32 pra aba Diagnóstico (a página busca a cada 5 s)
    int rev = ESP.getChipRevision();  // core 3.x: 101 = v1.1
    char json[384];  // ponytail: SSID com aspas quebraria o JSON; escape se um dia aparecer uma rede assim
    snprintf(json, sizeof json,
             "{\"chip\":\"%s v%d.%d\",\"mhz\":%lu,\"ip\":\"%s\",\"mac\":\"%s\",\"ssid\":\"%s\",\"rssi\":%d,"
             "\"uptime\":%lu,\"heap\":%lu,\"heapTotal\":%lu,\"firmware\":\"%s %s\"}",
             ESP.getChipModel(), rev / 100, rev % 100, (unsigned long)ESP.getCpuFreqMHz(), WiFi.localIP().toString().c_str(),
             WiFi.macAddress().c_str(), WiFi.SSID().c_str(), WiFi.RSSI(), millis() / 1000,
             (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getHeapSize(), __DATE__, __TIME__);
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(200, "application/json", json);
  });
  server.on("/historico", [] {  // {"intervalo":60,"idade":s,"cm":[mais antigo … mais novo]}; null = minuto sem leitura
    int s = canal();
    String json;
    json.reserve(histQtd * 6 + 64);
    json = "{\"intervalo\":" + String(HIST_MS / 1000) + ",\"idade\":" + String((millis() - histInicio) / 1000) + ",\"cm\":[";
    for (int i = 0; i < histQtd; i++) {
      float v = hist[s][(histFim - histQtd + i + HIST_N) % HIST_N];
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

  // Um sensor por vez, em rodízio a cada 35 ms: cada um pulsa a cada ~105 ms (menos de 60 ms entre pulsos do mesmo
  // sensor dá eco fantasma) e o servidor web não fica travado esperando 3 pulseIn seguidos.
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
  ultimaCm[s] = us ? us * SOM_CM_POR_US / 2 : NAN;
  if (!isnan(ultimaCm[s])) { somaCm[s] += ultimaCm[s]; contaCm[s]++; }

  if (s == N - 1) {  // fim da volta: turbidez e uma linha na serial
    ultimaTurb = analogReadMilliVolts(TURBIDEZ) * TURB_DIVISOR / 1000;
    for (int i = 0; i < N; i++) {
      if (isnan(ultimaCm[i])) Serial.printf("ultrassom %d: ---- | ", i + 1);
      else Serial.printf("ultrassom %d: %.1f cm | ", i + 1, ultimaCm[i]);
    }
    Serial.printf("turbidez %.2f V\n", ultimaTurb);
  }
  s = (s + 1) % N;

  if (millis() - histInicio >= HIST_MS) {  // fecha o minuto dos 3 sensores
    histInicio += HIST_MS;
    for (int i = 0; i < N; i++) {
      hist[i][histFim] = contaCm[i] ? somaCm[i] / contaCm[i] : NAN;
      somaCm[i] = 0;
      contaCm[i] = 0;
    }
    histFim = (histFim + 1) % HIST_N;
    if (histQtd < HIST_N) histQtd++;
  }
}
