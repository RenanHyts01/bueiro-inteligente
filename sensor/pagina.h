// Página servida pelo ESP32 em "/": resumo no topo, mapa com um marcador por sensor (cor pelo nível da água),
// tabela dos sensores, e painel do sensor selecionado (Operação: nível, turvação, tendência, chuva e gráfico;
// Diagnóstico: pinos, dados do ESP32 (/info) e log da ligação dos fios). Busca /estado a cada ~100 ms (gráfico de 5 min, só na memória
// do navegador) e /historico a cada minuto (gráfico de 1 h e 24 h). Prévia sem o ESP32: python3 sensor/preview.py
// Com LoRa + Postgres quem serve esta página é o sensor/servidor.py (docker compose up), com as mesmas rotas.
// ponytail: polling simples; troque por WebSocket/SSE se precisar de muitas telas abertas ou de mais de ~10 Hz.
const char PAGINA[] = R"html(<!doctype html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Bueiro Inteligente</title>
<link rel="icon" id="favicon" href="data:,">
<link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.css" integrity="sha512-h9FcoyWjHcOcmEVkxOfTLnmZFWIH0iZhZT1H2TbOq55xssQGEJHEaIm+PgoUaZbRvQTNTluNOEfb1ZRy6D3BOw==" crossorigin="anonymous">
<link rel="stylesheet" href="https://cdn.jsdelivr.net/npm/uplot@1.6.32/dist/uPlot.min.css" integrity="sha256-32MMao1vjur/JktQ9zzlsRT2Rv/ZoLt08EmwoAE1+gQ=" crossorigin="anonymous">
<script src="https://cdnjs.cloudflare.com/ajax/libs/leaflet/1.9.4/leaflet.min.js" integrity="sha512-puJW3E/qXDqYp9IfhAI54BJEaWIfloJ7JWs7OeD5i6ruC9JZL1gERT1wjtwXFlh7CjE7ZJ+/vcRZRkIYIb6p4g==" crossorigin="anonymous"></script>
<script src="https://cdn.jsdelivr.net/npm/uplot@1.6.32/dist/uPlot.iife.min.js" integrity="sha256-GcjUxq2Ikpp59K5J1vcWFWbf0Lo9FcxJXpdPeH63jx8=" crossorigin="anonymous"></script>
<script>
  // Sem internet (CDN fora): usa as cópias locais em sensor/lib, servidas pelo servidor.py e pelo preview.py em /lib/
  if (!window.L) document.write('<link rel="stylesheet" href="/lib/leaflet.css"><script src="/lib/leaflet.js"><\/script>');
  if (!window.uPlot) document.write('<link rel="stylesheet" href="/lib/uPlot.min.css"><script src="/lib/uPlot.iife.min.js"><\/script>');
</script>
<style>
  :root { color-scheme: light; --surface: #fcfcfb; --text: #0b0b0b; --muted: #52514e; --grid: #e6e5e0; --series: #2a78d6; --sem-leitura: #8a8984; }
  @media (prefers-color-scheme: dark) {
    :root { color-scheme: dark; --surface: #1a1a19; --text: #ffffff; --muted: #c3c2b7; --grid: #33332f; --series: #3987e5; --sem-leitura: #6f6e69; }
  }
  * { box-sizing: border-box; }
  body { margin: 0; font: 16px system-ui, sans-serif; background: var(--surface); color: var(--text); }
  header { padding: 10px 16px; border-bottom: 1px solid var(--grid); display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 8px; }
  h1 { font-size: 18px; margin: 0; }
  .acoes { display: flex; flex-wrap: wrap; gap: 8px; }
  button { font: inherit; font-size: 14px; color: var(--text); background: var(--surface); border: 1px solid var(--grid); border-radius: 6px; padding: 6px 10px; cursor: pointer; }
  .acoes a { font-size: 14px; color: var(--text); text-decoration: none; border: 1px solid var(--grid); border-radius: 6px; padding: 6px 10px; }
  button:hover, .acoes a:hover { border-color: var(--muted); }
  button[aria-pressed="true"] { background: var(--text); color: var(--surface); border-color: var(--text); }

  #resumo { display: grid; grid-template-columns: repeat(auto-fit, minmax(140px, 1fr)); gap: 1px; background: var(--grid); border-bottom: 1px solid var(--grid); }
  .kpi { background: var(--surface); padding: 8px 16px; }
  .kpi span { display: block; font-size: 12px; color: var(--muted); }
  .kpi strong { font-size: 24px; font-variant-numeric: tabular-nums; }
  .kpi small { margin-left: 6px; font-size: 13px; color: var(--muted); }

  #mapa { height: 45vh; min-height: 280px; }
  #painel { padding: 16px; min-width: 0; }
  #lista { overflow: auto; border-top: 1px solid var(--grid); }
  @media (min-width: 900px) {
    body { height: 100dvh; display: flex; flex-direction: column; }
    main { flex: 1; min-height: 0; display: grid; grid-template-columns: 1fr 400px; grid-template-rows: 1fr auto; grid-template-areas: 'mapa painel' 'lista painel'; }
    #mapa { grid-area: mapa; height: auto; }
    #painel { grid-area: painel; overflow-y: auto; border-left: 1px solid var(--grid); }
    #lista { grid-area: lista; max-height: 30vh; }
  }

  h2 { font-size: 16px; margin: 0; }
  [role=tablist] { display: flex; gap: 4px; margin: 8px 0 16px; border-bottom: 1px solid var(--grid); }
  [role=tab] { border: 0; border-bottom: 2px solid transparent; border-radius: 0; background: none; padding: 6px 4px; margin-right: 12px; color: var(--muted); }
  [role=tab][aria-selected=true] { color: var(--text); border-bottom-color: var(--text); font-weight: 600; }

  .leitura { display: flex; align-items: center; gap: 16px; }
  #corte { flex: none; }
  #corte .agua { fill: var(--cor, var(--sem-leitura)); }
  #valor { font-size: 48px; font-weight: 600; font-variant-numeric: tabular-nums; line-height: 1.1; }
  .detalhe { font-size: 13px; color: var(--muted); margin: 2px 0 8px; min-height: 1.2em; }
  #rotulo, .ponto { display: inline-flex; align-items: center; gap: 6px; }
  #rotulo { font-size: 14px; font-weight: 600; }
  #rotulo::before, .ponto::before { content: ''; flex: none; width: 10px; height: 10px; border-radius: 50%; background: var(--cor, var(--sem-leitura)); }
  .linha { margin: 12px 0 0; font-size: 14px; font-variant-numeric: tabular-nums; }
  #chuva { color: var(--muted); }
  #turv { width: 140px; vertical-align: middle; }

  .legenda { margin: 20px 0 28px; }
  .legenda p, .titulo-grafico { margin: 0 0 6px; font-size: 12px; color: var(--muted); }
  .legenda .trilho { position: relative; }
  .legenda .barra { height: 8px; border-radius: 4px; }
  .legenda .marcas { position: relative; height: 16px; font-size: 12px; color: var(--muted); }
  .legenda .marcas span { position: absolute; top: 4px; transform: translateX(-50%); }
  #ponteiro { position: absolute; top: -4px; width: 4px; height: 16px; border-radius: 2px; background: var(--text); outline: 2px solid var(--surface); transform: translateX(-50%); }
  .grafico { min-height: 220px; }
  .cabeca-grafico { display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 8px; margin-bottom: 6px; }
  .cabeca-grafico .titulo-grafico { margin: 0; }
  .periodos { display: flex; }
  .periodos button { font-size: 12px; padding: 3px 8px; border-radius: 0; margin-left: -1px; }
  .periodos button:first-child { border-radius: 6px 0 0 6px; }
  .periodos button:last-child { border-radius: 0 6px 6px 0; }
  .u-legend { font-size: 13px; color: var(--muted); text-align: left; }

  dl { display: grid; grid-template-columns: auto 1fr; gap: 6px 16px; margin: 0 0 20px; font-size: 14px; }
  dt { color: var(--muted); }
  dd { margin: 0; font-variant-numeric: tabular-nums; }
  h3 { font-size: 14px; margin: 0; }
  h3.secao { margin-top: 24px; }
  #eventos { margin: 8px 0 0; padding: 0; list-style: none; font-size: 14px; font-variant-numeric: tabular-nums; }
  #eventos li { padding: 6px 0; border-bottom: 1px solid var(--grid); }
  #eventos .ponto { font-weight: 600; }
  #log, #pl-log { margin: 8px 0 0; padding: 0; list-style: none; font: 13px ui-monospace, monospace; }
  #log li, #pl-log li { padding: 4px 0; border-bottom: 1px solid var(--grid); }
  #log li:first-child, #pl-log li:first-child { font-weight: 600; }
  #pinos { overflow-x: auto; }
  #pinos th, #pinos td { padding: 4px 8px; position: static; }
  #pinos td:last-child { white-space: normal; }
  #pinos .fora td { color: var(--muted); }
  /* Aba ESP32: a placa vista de cima, USB pra baixo; fileira 3 (junto do USB) embaixo */
  .placa { --pino-3v3: #b93a2b; --pino-gnd: #2457a0; --mudou: #e0a100; display: grid; grid-template-columns: 1fr 36px 1fr; gap: 6px; margin-top: 12px; font-size: 13px; font-variant-numeric: tabular-nums; }
  .placa ol { list-style: none; margin: 0; padding: 0; display: flex; flex-direction: column-reverse; gap: 2px; }
  .placa li { display: flex; align-items: center; gap: 6px; height: 24px; }
  #pl-prg li { justify-content: flex-end; }
  .placa small { color: var(--muted); }
  .placa b { min-width: 26px; text-align: center; }
  .placa .v { min-width: 84px; padding: 2px 6px; border: 1px solid var(--grid); border-radius: 4px; text-align: center; white-space: nowrap;
    background: linear-gradient(90deg, color-mix(in oklch, var(--series) 30%, transparent) var(--nivel, 0%), transparent 0); }
  .placa .v:empty { visibility: hidden; }
  .placa .A .v { background: var(--pino-3v3); border-color: var(--pino-3v3); color: #fff; }
  .placa .B .v { background: var(--pino-gnd); border-color: var(--pino-gnd); color: #fff; }
  .placa .fora { color: var(--muted); }
  .placa .fora .v { border-style: dashed; }
  .placa .mudou .v { outline: 2px solid var(--mudou); outline-offset: 1px; }
  .placa .pcb { display: flex; flex-direction: column; justify-content: space-between; align-items: center; padding: 6px 0; border-radius: 4px;
    background: var(--grid); color: var(--muted); font-size: 11px; }
  .placa .pcb span { writing-mode: vertical-rl; }

  table { width: 100%; border-collapse: collapse; font-size: 14px; font-variant-numeric: tabular-nums; }
  th, td { text-align: left; padding: 8px 16px; border-bottom: 1px solid var(--grid); white-space: nowrap; }
  th { font-size: 13px; color: var(--muted); position: sticky; top: 0; background: var(--surface); }
  th button { border: 0; background: none; padding: 0; font-size: inherit; font-weight: 600; color: inherit; }
  th[aria-sort] button { color: var(--text); }
  th[aria-sort=ascending] button::after { content: ' ↑'; }
  th[aria-sort=descending] button::after { content: ' ↓'; }
  tbody tr { cursor: pointer; }
  tbody tr:hover, tbody tr.ativo { background: color-mix(in oklch, var(--grid) 60%, transparent); }

  /* Modo TV: tela cheia para sala de controle, letras maiores, sem tabela; alterna os sensores sozinho */
  body.tv #lista, body.tv .acoes > :not(#tv) { display: none; }
  body.tv #valor { font-size: 88px; }
  body.tv .kpi strong { font-size: 36px; }
  @media (min-width: 900px) { body.tv main { grid-template-columns: 1fr 520px; } }

  /* Marcador: bolinha com o desenho do HC-SR04 (placa + dois transdutores), cor em --cor */
  .marcador { --cor: var(--sem-leitura); }
  .marcador svg { display: block; overflow: visible; filter: drop-shadow(0 1px 2px rgb(0 0 0 / .35)); }
  .marcador .cor { fill: var(--cor); }
  .marcador .pulso { transform-box: fill-box; transform-origin: center; animation: pulso 2s ease-out infinite; }
  .marcador.sem-dado .pulso { display: none; }
  @keyframes pulso { from { transform: scale(1); opacity: .5; } to { transform: scale(1.9); opacity: 0; } }
  @media (prefers-reduced-motion: reduce) { .marcador .pulso { display: none; } }
</style>
</head>
<body>
<header>
  <h1>Bueiro Inteligente</h1>
  <div class="acoes">
    <button id="som" aria-pressed="false">🔔 Som de alerta</button>
    <button id="tv">Modo TV</button>
    <button id="csv">Exportar CSV</button>
    <a href="/maquete">Maquete</a>  <!-- só no servidor.py/preview.py; o ESP32 sozinho não serve /maquete -->
    <a href="/banco">Banco de dados</a>  <!-- só no servidor.py/servidor_memoria.py: tabela das leituras gravadas -->
  </div>
</header>
<section id="resumo" aria-label="Resumo">
  <div class="kpi"><span>Online</span><strong id="k-online">–</strong></div>
  <div class="kpi"><span>Em atenção</span><strong id="k-atencao">–</strong></div>
  <div class="kpi"><span>Críticos</span><strong id="k-critico">–</strong></div>
  <div class="kpi"><span>Maior nível</span><strong id="k-maior">–</strong><small id="k-maior-nome"></small></div>
</section>
<main>
  <div id="mapa" role="region" aria-label="Mapa dos sensores"></div>
  <section id="painel">
    <h2 id="nome">–</h2>
    <div role="tablist">
      <button role="tab" id="aba-op" aria-selected="true" aria-controls="op">Operação</button>
      <button role="tab" id="aba-diag" aria-selected="false" aria-controls="diag">Diagnóstico</button>
      <button role="tab" id="aba-pinos" aria-selected="false" aria-controls="pinos">Pinos</button>
      <button role="tab" id="aba-placa" aria-selected="false" aria-controls="placa">ESP32</button>
    </div>
    <div id="op" role="tabpanel" aria-labelledby="aba-op">
      <div class="leitura">
        <!-- Bueiro em corte: sensor na tampa, água subindo do fundo (100% = água encostando no sensor) -->
        <svg id="corte" viewBox="0 0 64 104" width="64" height="104" aria-hidden="true">
          <rect x="7.5" y="10" width="49" height="86.5" fill="var(--grid)"/>
          <rect class="agua" id="agua" x="7.5" y="96.5" width="49" height="0"/>
          <line id="feixe" x1="32" y1="10" x2="32" y2="96.5" stroke="var(--muted)" stroke-width="1.5" stroke-dasharray="2 3"/>
          <path d="M6 6V98H58V6" fill="none" stroke="var(--muted)" stroke-width="3"/>
          <rect x="20" y="2" width="24" height="8" rx="2" fill="var(--text)"/>
        </svg>
        <div>
          <div id="valor">–</div>
          <div id="detalhe" class="detalhe"></div>
          <div id="rotulo" aria-live="polite">Conectando…</div>
        </div>
      </div>
      <p class="linha"><label for="turv">Turvação</label> <meter id="turv" min="0" max="100" low="30" high="60" optimum="0" value="0"></meter> <span id="turv-txt">–</span></p>
      <p id="tendencia" class="linha"></p>
      <p id="chuva" class="linha"></p>
      <div class="legenda" aria-hidden="true">
        <p>Nível da água (% do bueiro cheio)</p>
        <div class="trilho">
          <div class="barra" id="barra"></div>
          <div class="marcas" id="marcas"></div>
          <div id="ponteiro" hidden></div>
        </div>
      </div>
      <div class="cabeca-grafico">
        <p class="titulo-grafico" id="titulo-grafico"></p>
        <div class="periodos" role="group" aria-label="Período do gráfico">
          <button data-s="300" aria-pressed="true">5 min</button><button data-s="3600" aria-pressed="false">1 h</button><button data-s="86400" aria-pressed="false">24 h</button>
        </div>
      </div>
      <div class="grafico" id="grafico" role="img" aria-label="Altura da água em cm ao longo do tempo"></div>
      <h3 class="secao">Hoje</h3>
      <p id="extremos" class="linha"></p>
      <h3 class="secao">Eventos nas últimas 24 h</h3>
      <p id="contagem" class="linha"></p>
      <ul id="eventos"></ul>
    </div>
    <div id="diag" role="tabpanel" aria-labelledby="aba-diag" hidden>
      <dl>
        <dt>Distância medida</dt><dd id="d-dist">–</dd>
        <dt>Última leitura</dt><dd id="d-ultima">–</dd>
        <dt>Leituras válidas</dt><dd id="d-validas">–</dd>
        <dt>Pinos (pull-up)</dt><dd id="d-pinos">–</dd>
      </dl>
      <h3>ESP32</h3>
      <dl id="esp"></dl>
      <h3>Ligação dos fios</h3>
      <ul id="log"></ul>
    </div>
    <div id="pinos" role="tabpanel" aria-labelledby="aba-pinos" hidden>
      <p id="p-estado" class="linha">Carregando…</p>
      <table>
        <thead><tr><th>Furo</th><th>Pino</th><th>Uso</th><th>O que chega</th></tr></thead>
        <tbody id="p-linhas"></tbody>
      </table>
    </div>
    <div id="placa" role="tabpanel" aria-labelledby="aba-placa" hidden>
      <p id="pl-estado" class="linha">Carregando…</p>
      <div class="placa">
        <ol id="pl-prg" aria-label="Lado PRG (furos A)"></ol>
        <div class="pcb" aria-hidden="true"><span>Heltec V2</span><span>USB</span></div>
        <ol id="pl-rst" aria-label="Lado RST (furos J)"></ol>
      </div>
      <h3 class="secao">O que mudou</h3>
      <ul id="pl-log"></ul>
    </div>
  </section>
  <section id="lista" aria-label="Sensores">
    <table>
      <thead><tr>
        <th data-col="nome"><button>Sensor</button></th>
        <th data-col="nivel" aria-sort="descending"><button>Nível</button></th>
        <th>Status</th>
        <th data-col="tendencia"><button>Tendência</button></th>
        <th data-col="ultima"><button>Última leitura</button></th>
      </tr></thead>
      <tbody id="linhas"></tbody>
    </table>
  </section>
</main>

<script>
  // Onde cada sensor fica no mapa. url '' = este ESP32; outro ESP32 na rede: 'http://IP_DELE'.
  // profundidade: cm do sensor até o fundo VAZIO. Calibração: com o bueiro seco, use a "distância medida"
  // que aparece no painel. Altura da água = profundidade − distância medida.
  // turbidez: volts do sensor de turbidez em água limpa (0% de turvação) e tampado (100%); entre os dois é linear.
  // Medido em bancada em 28/10/2026 (ST100 em 3V3, OUT direto no pino 36):
  //   água clara ............ 1,80 V →   0%
  //   carvão assentando ..... 1,30 V →  30%
  //   carvão misturado ...... 1,20 V →  36%
  //   sensor tampado ........ 0,14 V → 100%  (0,14 V é o mínimo que o ADC do ESP32 lê)
  // Recalibre 'limpa' com a água do próprio bueiro. ponytail: % relativa, não NTU — NTU exige amostras de turbidez conhecida.
  // canal: qual dos ultrassons do ESP32 (0 = TRIG 33/ECHO 32, 1 = 23/22, 2 = 13/17 — ver sensor.ino).
  const SENSORES = [
    { nome: 'Bueiro 1', lat: -22.62847, lng: -43.89821, url: '', canal: 0, profundidade: 15.5, turbidez: { limpa: 1.80, opaco: 0.14 } },  // Praça Getúlio Vargas, centro de Piraí (RJ) — troque pelo ponto exato
    { nome: 'Bueiro 2', lat: -22.62700, lng: -43.89650, url: '', canal: 1, profundidade: 15.5 },  // pontos provisórios perto do Bueiro 1 — troque pelos reais
    { nome: 'Bueiro 3', lat: -22.63000, lng: -43.89980, url: '', canal: 2, profundidade: 15.5 },
  ];
  // Zona cega do HC-SR04: mais perto que isso o eco volta antes de o sensor escutar e ele não mede (encostado = sem eco).
  // Em bancada, em 07/12/2026, a menor distância lida foi 2,2 cm e as leituras próximas ficaram de 3,0 cm para cima.
  // Por isso 100% = água a ZONA_CEGA_CM do sensor, e não encostada nele. cheio = cm de água com o bueiro 100% cheio.
  const ZONA_CEGA_CM = 3;
  for (const s of SENSORES) s.cheio = s.profundidade - ZONA_CEGA_CM;
  // Sem eco logo depois de uma leitura a até PERTO_CM: a água entrou na zona cega (colada no sensor), então conta como
  // 100% até voltar uma leitura válida. Sem eco vindo de longe continua "sem leitura" (fio solto, sensor torto etc.).
  const PERTO_CM = ZONA_CEGA_CM + 2;

  // Cor do marcador pelo nível da água (% do bueiro cheio). Abaixo da primeira faixa fica a cor dela (seco = Normal);
  // entre duas faixas a cor faz uma transição. O rótulo é o da faixa mais perto: Normal até 70%, Atenção até 90%, depois Crítico.
  const FAIXAS = [
    { pct: 60,  cor: '#0ca30c', rotulo: 'Normal' },
    { pct: 80,  cor: '#fab219', rotulo: 'Atenção' },
    { pct: 100, cor: '#d03b3b', rotulo: 'Crítico' },
  ];
  const MAX_PONTOS = 3000;  // ~5 min a 10 leituras/s: é o que o gráfico e o CSV mostram
  // Tendência = regressão linear da altura da água no último JANELA_TENDENCIA_S. Abaixo de ESTAVEL_CM_MIN
  // conta como estável; aumente se a seta ficar pulando com o bueiro parado (ruído do sensor).
  const JANELA_TENDENCIA_S = 60, ESTAVEL_CM_MIN = 0.5;
  // Alerta (som + título da aba): quando o nível entra na faixa Crítico (a última).
  // Só desliga abaixo de LIMITE_ALERTA − HISTERESE, pra não apitar sem parar com o ruído em cima do limite.
  const LIMITE_ALERTA = (FAIXAS.at(-2).pct + FAIXAS.at(-1).pct) / 2, HISTERESE = 5;

  const fmt = (v, casas = 1) => v.toLocaleString('pt-BR', { minimumFractionDigits: casas, maximumFractionDigits: casas });
  const texto = (id, t) => { document.getElementById(id).textContent = t; };
  const css = n => getComputedStyle(document.documentElement).getPropertyValue(n).trim();

  function corPara(pct) {
    if (pct <= FAIXAS[0].pct) return FAIXAS[0].cor;
    for (let i = 1; i < FAIXAS.length; i++) {
      const a = FAIXAS[i - 1], b = FAIXAS[i];
      if (pct <= b.pct) return `color-mix(in oklch, ${b.cor} ${Math.round((pct - a.pct) / (b.pct - a.pct) * 100)}%, ${a.cor})`;
    }
    return FAIXAS.at(-1).cor;
  }
  // volts do sensor de turbidez → % de turvação (0 = água limpa, 100 = tampado), pela calibração do sensor
  const turvacao = (s, v) => Math.min(100, Math.max(0, (s.turbidez.limpa - v) / (s.turbidez.limpa - s.turbidez.opaco) * 100));
  const faixaPara = pct => FAIXAS.reduce((perto, f) => Math.abs(f.pct - pct) < Math.abs(perto.pct - pct) ? f : perto);
  const posicao = pct => Math.min(100, Math.max(0, pct));  // legenda vai de 0 a 100%
  // distância medida (cm) → altura da água (cm, entre 0 e o nível cheio) e % cheio
  function nivel(s, distancia) {
    const agua = Math.min(s.cheio, Math.max(0, s.profundidade - distancia));
    return { agua, pct: agua / s.cheio * 100 };
  }
  // Faixas do fundo do gráfico, em cm de água: cada uma vai até o meio do caminho pra vizinha (mesma regra do faixaPara)
  const faixasEmCm = prof => FAIXAS.map((f, i) => ({
    ...f,
    de: i ? (FAIXAS[i - 1].pct + f.pct) / 200 * prof : 0,
    ate: i < FAIXAS.length - 1 ? (f.pct + FAIXAS[i + 1].pct) / 200 * prof : prof,
  }));

  // cm/min da altura da água (regressão linear), ou null se ainda não tem leitura suficiente na janela
  function taxa({ hist: { t, agua } }) {
    const desde = Date.now() / 1000 - JANELA_TENDENCIA_S;
    let i = t.length;
    while (i > 0 && t[i - 1] >= desde) i--;
    const n = t.length - i;
    if (n < 20 || t.at(-1) - t[i] < JANELA_TENDENCIA_S / 3) return null;
    let mx = 0, my = 0, num = 0, den = 0;
    for (let k = i; k < t.length; k++) { mx += t[k]; my += agua[k]; }
    mx /= n; my /= n;
    for (let k = i; k < t.length; k++) { num += (t[k] - mx) * (agua[k] - my); den += (t[k] - mx) ** 2; }
    return den ? num / den * 60 : null;
  }
  function tendencia(s) {
    if (s.taxa === null || !s.leitura) return null;
    if (Math.abs(s.taxa) < ESTAVEL_CM_MIN) return { curta: '→ estável', longa: '→ Estável' };
    const v = `${fmt(Math.abs(s.taxa))} cm/min`, min = (s.cheio - s.leitura.agua) / s.taxa;
    return {
      curta: `${s.taxa > 0 ? '↑' : '↓'} ${v}`,
      longa: `${s.taxa > 0 ? '↑ Subindo' : '↓ Descendo'} ${v}${s.taxa > 0 && min <= 180 ? ` · cheio em ~${Math.ceil(min)} min` : ''}`,
    };
  }
  function ha(ms) {
    if (!ms) return 'nunca';
    const s = Math.round((Date.now() - ms) / 1000);
    return s < 2 ? 'agora' : s < 60 ? `há ${s} s` : s < 3600 ? `há ${Math.floor(s / 60)} min` : `há ${Math.floor(s / 3600)} h`;
  }

  // eco/trig: nível dos pinos do sensor com pull-up — 0 = algo puxando pra GND (o ECHO faz isso em repouso).
  // pinoEco/pinoTrig vêm do /estado; firmware antigo não manda, aí vale o 32/33 de antes.
  function diagnostico({ cm, eco, trig, pinoEco = 32, pinoTrig = 33 }) {
    if (cm !== null) return `✓ Sensor funcionando: amarelo no ${pinoTrig} (TRIG) e verde no ${pinoEco} (ECHO) estão certos`;
    if (eco === 0) return `◐ Pino ${pinoEco} tem algo ligado (deve ser o ECHO ✓), mas o sensor não respondeu: confira o amarelo no ${pinoTrig} — ou o sensor precisa de 5V`;
    if (trig === 0) return `✗ O sinal do sensor está chegando no pino ${pinoTrig}: parece que o verde (ECHO) está no ${pinoTrig} — troque o amarelo com o verde`;
    return `✗ Nada nos pinos ${pinoEco} e ${pinoTrig}: fios soltos ou sensor sem energia (vermelho no 3V3, preto no GND)`;
  }

  function registrar(s, msg) {
    if (msg === s.ultimoLog) return;  // só registra quando muda
    s.ultimoLog = msg;
    const li = document.createElement('li');
    li.textContent = `${new Date().toLocaleTimeString('pt-BR')}  ${s.nome}: ${msg}`;
    const lista = document.getElementById('log');
    lista.prepend(li);
    if (lista.children.length > 50) lista.lastChild.remove();
  }

  // Som de alerta: o navegador só deixa tocar depois de um clique, por isso o botão.
  // ponytail: sem Notification API — ela exige HTTPS e o ESP32 serve http://bueiro.local.
  let audio = null, ultimoBipe = 0;
  function bipe() {
    ultimoBipe = Date.now();
    if (!audio) return;
    for (let i = 0; i < 3; i++) {
      const o = audio.createOscillator(), g = audio.createGain(), t = audio.currentTime + i * 0.35;
      o.frequency.value = 880;
      g.gain.setValueAtTime(0.2, t);
      g.gain.setValueAtTime(0, t + 0.2);
      o.connect(g).connect(audio.destination);
      o.start(t);
      o.stop(t + 0.2);
    }
  }
  document.getElementById('som').onclick = e => {
    audio = audio ? (audio.close(), null) : new AudioContext();
    e.currentTarget.setAttribute('aria-pressed', !!audio);
    bipe();  // confirma que o som está saindo
  };

  // Legenda: a mesma transição de cores do marcador, com a marca de cada faixa
  document.getElementById('barra').style.background =
    `linear-gradient(to right in oklch, ${FAIXAS.map(f => `${f.cor} ${posicao(f.pct)}%`).join(', ')})`;
  for (const pct of [0, ...FAIXAS.map(f => f.pct)]) {
    const marca = document.createElement('span');
    marca.style.left = `${posicao(pct)}%`;
    marca.textContent = pct;
    document.getElementById('marcas').append(marca);
  }

  const mapa = L.map('mapa');
  L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png', {
    maxZoom: 19,
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
  }).addTo(mapa);
  mapa.fitBounds(SENSORES.map(s => [s.lat, s.lng]), { maxZoom: 16, padding: [40, 40] });

  const icone = L.divIcon({
    className: 'marcador',
    iconSize: [36, 36],
    iconAnchor: [18, 18],
    html: `<svg viewBox="0 0 36 36" width="36" height="36" aria-hidden="true">
      <circle class="cor pulso" cx="18" cy="18" r="16"/>
      <circle class="cor" cx="18" cy="18" r="16" stroke="#fff" stroke-width="2"/>
      <rect x="7" y="12.5" width="22" height="11" rx="2.5" fill="#fff"/>
      <circle class="cor" cx="12.5" cy="18" r="3.6"/>
      <circle class="cor" cx="23.5" cy="18" r="3.6"/>
    </svg>`,
  });

  // Gráfico (uPlot): faixas de nível no fundo, linha da água, cursor com o valor na legenda
  const elGrafico = document.getElementById('grafico');
  const alturaGrafico = () => document.body.classList.contains('tv') ? 320 : 220;
  let periodo = 300;  // s: 5 min = leituras ao vivo; 1 h e 24 h = médias por minuto do /historico
  const hora = v => new Date(v * 1000).toLocaleTimeString('pt-BR', periodo > 300 ? { hour: '2-digit', minute: '2-digit' } : undefined);
  // Pontos do período escolhido (também é o que vai pro CSV). Em 1 h/24 h a leitura atual entra no fim, pra linha chegar até agora.
  function serie(s) {
    if (periodo <= 300) return s.hist;
    const h = s.hist24 ?? { t: [], agua: [], dist: [] }, desde = Date.now() / 1000 - periodo;
    let i = 0;
    while (i < h.t.length && h.t[i] < desde) i++;
    const r = { t: h.t.slice(i), agua: h.agua.slice(i), dist: h.dist.slice(i) };
    if (s.leitura) { r.t.push(Date.now() / 1000); r.agua.push(s.leitura.agua); r.dist.push(s.leitura.cm); }
    return r;
  }
  const dadosGrafico = () => { const r = serie(selecionado); return [r.t, r.agua]; };
  // /historico não tem relógio: "idade" = segundos desde que o minuto mais novo fechou; o horário vem do relógio do navegador
  async function buscarHistorico(s) {
    try {
      const { intervalo, idade, cm } = await (await fetch(`${s.url}/historico?s=${s.canal ?? 0}`, { signal: AbortSignal.timeout(5000) })).json();
      const fim = Date.now() / 1000 - idade - intervalo / 2;  // meio do minuto mais novo
      s.hist24 = { t: cm.map((_, i) => fim - (cm.length - 1 - i) * intervalo), dist: cm, agua: cm.map(d => d === null ? null : nivel(s, d).agua) };
      s.eventos = eventos(s);
    } catch {
      s.hist24 = null;  // ESP32 fora do ar, ou firmware antigo sem /historico
    }
    if (s === selecionado) mostrarHistorico(s);
  }

  // Linha do tempo: o status de cada minuto do histórico, registrando só quando muda (FAIXAS em ordem de gravidade).
  // Pra baixar de faixa precisa ficar HISTERESE pontos abaixo do limite, igual ao alerta: senão a média oscilando
  // em cima do limite vira um monte de eventos. O primeiro evento é o status no começo do histórico.
  function eventos(s) {
    const { t, agua } = s.hist24, lista = [];
    let atual = -1;
    t.forEach((tm, i) => {
      if (agua[i] === null) return;
      const pct = agua[i] / s.cheio * 100, nova = FAIXAS.indexOf(faixaPara(pct));
      const limite = atual > 0 ? (FAIXAS[atual - 1].pct + FAIXAS[atual].pct) / 2 : 0;
      if (atual === -1 || nova > atual || (nova < atual && pct < limite - HISTERESE)) {
        atual = nova;
        lista.push({ t: tm, faixa: FAIXAS[nova] });
      }
    });
    lista.forEach((e, i) => { e.dur = (lista[i + 1]?.t ?? Date.now() / 1000) - e.t; });
    return lista;
  }
  const meiaNoite = () => new Date().setHours(0, 0, 0, 0) / 1000;
  const hhmm = v => `${v < meiaNoite() ? 'ontem ' : ''}${new Date(v * 1000).toLocaleTimeString('pt-BR', { hour: '2-digit', minute: '2-digit' })}`;
  const duracao = s => s < 3600 ? `${Math.max(1, Math.round(s / 60))} min` : `${Math.floor(s / 3600)} h ${Math.round(s % 3600 / 60)} min`;

  function mostrarHistorico(s) {  // máx/mín de hoje e eventos das últimas 24 h, na aba Operação
    const lista = document.getElementById('eventos');
    lista.replaceChildren();
    if (!s.hist24) {
      const t = s.hist24 === undefined ? 'Carregando histórico…' : 'Histórico indisponível neste ESP32';
      texto('extremos', t);
      texto('contagem', t);
      return;
    }
    let max = null, min = null;
    s.hist24.t.forEach((t, i) => {
      const v = s.hist24.agua[i];
      if (t < meiaNoite() || v === null) return;
      if (!max || v > max.v) max = { v, t };
      if (!min || v < min.v) min = { v, t };
    });
    const ponto = p => `${fmt(p.v)} cm (${fmt(p.v / s.cheio * 100, 0)}%) às ${hhmm(p.t)}`;
    texto('extremos', max ? `Máximo ${ponto(max)} · mínimo ${ponto(min)}` : 'Sem leituras desde a meia-noite');

    const partes = FAIXAS.slice(1).map(f => {
      const deles = s.eventos.filter(e => e.faixa === f), vezes = s.eventos.slice(1).filter(e => e.faixa === f).length;
      return deles.length && `${f.rotulo}: ${vezes}× (${duracao(deles.reduce((soma, e) => soma + e.dur, 0))} no total)`;
    }).filter(Boolean);
    texto('contagem', partes.length ? partes.join(' · ') : `Sempre ${FAIXAS[0].rotulo} nas últimas 24 h`);
    for (const [i, e] of s.eventos.entries()) {
      const li = document.createElement('li'), rotulo = document.createElement('span');
      rotulo.className = 'ponto';
      rotulo.style.setProperty('--cor', e.faixa.cor);
      rotulo.textContent = e.faixa.rotulo;
      li.append(`${i ? '' : 'desde '}${hhmm(e.t)} `, rotulo, ` · ${duracao(e.dur)}${i === s.eventos.length - 1 ? ' (até agora)' : ''}`);
      lista.prepend(li);  // mais novo em cima
    }
  }
  function tituloGrafico() {
    const s = selecionado;
    texto('titulo-grafico', `Altura da água (cm) · ${periodo <= 300 ? 'últimos 5 min, ao vivo'
      : s.hist24 === undefined ? 'carregando histórico…'
      : s.hist24 === null ? 'histórico indisponível neste ESP32'
      : `${periodo === 3600 ? 'última hora' : 'últimas 24 h'}, média por minuto`}`);
  }
  for (const b of document.querySelectorAll('.periodos button')) b.onclick = () => {
    periodo = +b.dataset.s;
    for (const outro of document.querySelectorAll('.periodos button')) outro.setAttribute('aria-pressed', outro === b);
    tituloGrafico();
    grafico.setData(dadosGrafico());
  };
  function desenharFaixas(u) {
    const { ctx } = u, { left, width } = u.bbox, dpr = devicePixelRatio;
    ctx.save();
    ctx.font = `${11 * dpr}px system-ui, sans-serif`;
    ctx.textBaseline = 'top';
    ctx.textAlign = 'left';  // o uPlot deixa 'right' dos rótulos do eixo
    for (const f of faixasEmCm(selecionado.cheio)) {
      const topo = u.valToPos(f.ate, 'y', true), base = u.valToPos(f.de, 'y', true);
      ctx.globalAlpha = 0.12;
      ctx.fillStyle = f.cor;
      ctx.fillRect(left, topo, width, base - topo);
      ctx.globalAlpha = 1;
      ctx.fillStyle = css('--muted');
      if (base - topo > 14 * dpr) ctx.fillText(f.rotulo, left + 6 * dpr, topo + 3 * dpr);
    }
    ctx.restore();
  }
  let grafico, selecionado = SENSORES[0];
  function criarGrafico() {  // recriado ao trocar claro/escuro: o uPlot guarda as cores na criação
    grafico?.destroy();
    grafico = new uPlot({
      width: elGrafico.clientWidth || 300,
      height: alturaGrafico(),
      scales: {
        x: { time: true, range: () => { const agora = Date.now() / 1000; return [agora - periodo, agora]; } },
        y: { range: () => [0, selecionado.cheio] },
      },
      series: [
        { label: 'Horário', value: (u, v) => v == null ? '–' : hora(v) },
        { label: 'Água', stroke: css('--series'), width: 2, points: { show: false }, value: (u, v) => v == null ? '–' : `${fmt(v)} cm` },
      ],
      axes: [
        { stroke: css('--muted'), grid: { show: false }, ticks: { stroke: css('--grid') }, space: 80, values: (u, vs) => vs.map(hora) },
        { stroke: css('--muted'), grid: { stroke: css('--grid'), width: 1 }, ticks: { show: false }, values: (u, vs) => vs.map(v => v.toLocaleString('pt-BR')) },
      ],
      cursor: { y: false, drag: { x: false, y: false }, points: { size: 8 } },
      hooks: { drawClear: [desenharFaixas] },
    }, dadosGrafico(), elGrafico);
  }
  new ResizeObserver(([e]) => grafico?.setSize({ width: e.contentRect.width, height: alturaGrafico() })).observe(elGrafico);
  matchMedia('(prefers-color-scheme: dark)').addEventListener('change', criarGrafico);

  let rotuloEm = 0;
  function selecionar(s, centralizar) {
    selecionado = s;
    rotuloEm = 0;
    texto('nome', s.nome);
    if (centralizar) mapa.panTo([s.lat, s.lng]);
    grafico.setData(dadosGrafico());
    tituloGrafico();
    mostrarHistorico(s);
    mostrarLeitura(s);
    renderizar();
    buscarChuva(s);
    mostrarInfo(s);
    buscarInfo(s);
  }

  function mostrarLeitura(s) {  // parte do painel que muda a cada leitura
    const l = s.leitura;
    const caixa = document.querySelector('.leitura');
    if (l) caixa.style.setProperty('--cor', corPara(l.pct)); else caixa.style.removeProperty('--cor');
    texto('valor', `${fmt(l ? l.agua : 0)} cm`);  // sem leitura mostra 0
    texto('detalhe', !l ? 'de água · 0% cheio · sem leitura do sensor'
      : `de água · ${fmt(l.pct, 0)}% cheio · ${l.encostou ? `água colada no sensor (a menos de ${fmt(ZONA_CEGA_CM)} cm)` : `distância medida ${fmt(l.cm)} cm`}`);
    const rotulo = document.getElementById('rotulo');
    const t = s.estado === undefined ? 'Conectando…' : !s.estado ? 'ESP32 offline' : l ? l.faixa.rotulo : 'Sensor sem leitura';
    if (rotulo.textContent !== t && performance.now() - rotuloEm > 2000) {  // aria-live: no máx. 1 anúncio a cada 2 s
      rotulo.textContent = t;
      rotuloEm = performance.now();
    }
    const ponteiro = document.getElementById('ponteiro');
    ponteiro.hidden = !l;
    if (l) ponteiro.style.left = `${posicao(l.pct)}%`;
    const v = s.turbidez ? s.estado?.turb ?? null : null, turv = v === null ? null : turvacao(s, v);
    document.getElementById('turv').value = turv ?? 0;
    texto('turv-txt', turv === null ? '0%' : `${fmt(turv, 0)}% · ${fmt(v, 2)} V`);
    const y = 96.5 - (l ? l.pct : 0) / 100 * 86.5;  // corte: fundo em y=96.5, sensor em y=10
    document.getElementById('agua').setAttribute('y', y);
    document.getElementById('agua').setAttribute('height', 96.5 - y);
    document.getElementById('feixe').setAttribute('y2', y);
  }

  function atualizar(s, estado) {  // estado = resposta de /estado, ou null se o ESP32 não respondeu
    if (estado?.t && estado.t === s.estado?.t) return;  // servidor.py: mesmo pacote LoRa da busca anterior (chega 1x/s)
    const medida = estado?.cm ?? null;  // distância medida
    const encostou = medida === null && !!estado && (s.ultimaCm ?? Infinity) <= PERTO_CM;
    if (medida !== null) s.ultimaCm = medida; else if (!estado) s.ultimaCm = null;
    const cm = encostou ? ZONA_CEGA_CM : medida;  // água na zona cega = 100% (veja PERTO_CM)
    s.estado = estado;
    s.validas.push(medida !== null);
    if (s.validas.length > 100) s.validas.shift();
    registrar(s, encostou ? '▲ Sem eco com a água colada no sensor (zona cega): contando como 100% cheio'
      : estado ? diagnostico(estado) : '✗ ESP32 não respondeu');

    if (cm === null) {
      if (Date.now() - (s.ultimaEm ?? 0) > 1000) s.leitura = null;  // eco perdido de vez em quando: segura a última leitura por 1 s
    } else {
      const { agua, pct } = nivel(s, cm);
      s.leitura = { cm, agua, pct, faixa: faixaPara(pct), encostou };
      s.ultimaEm = Date.now();
      s.hist.t.push(Date.now() / 1000);
      s.hist.agua.push(agua);
      s.hist.dist.push(medida);  // null quando é zona cega: o CSV não inventa uma distância que o sensor não mediu
      if (s.hist.t.length > MAX_PONTOS) for (const a of Object.values(s.hist)) a.shift();
      const antes = s.alerta;
      s.alerta = pct >= LIMITE_ALERTA - (antes ? HISTERESE : 0);
      if (s.alerta && !antes) { registrar(s, `⚠ Nível crítico: ${fmt(pct, 0)}% cheio`); bipe(); }
    }

    const l = s.leitura, el = s.marcador.getElement();
    el.style.setProperty('--cor', l ? corPara(l.pct) : 'var(--sem-leitura)');
    el.classList.toggle('sem-dado', !l);
    s.marcador.setTooltipContent(`${s.nome} · ${!estado ? '0% · offline' : !l ? '0% · sem leitura' : `${fmt(l.pct, 0)}% · ${l.faixa.rotulo}`}`);

    if (s !== selecionado) return;
    mostrarLeitura(s);
    if (l && periodo <= 300) grafico.setData(dadosGrafico());  // 1 h/24 h redesenham 1x por segundo no renderizar()
  }

  // Chuva (Open-Meteo: grátis, sem chave) no ponto do sensor selecionado; guarda 10 min, ou 1 min se falhar
  async function buscarChuva(s) {
    if (!s.chuva || Date.now() > s.chuva.validade) {
      try {
        const r = await (await fetch(`https://api.open-meteo.com/v1/forecast?latitude=${s.lat}&longitude=${s.lng}&current=precipitation&hourly=precipitation,precipitation_probability&forecast_hours=3&timezone=auto`, { signal: AbortSignal.timeout(5000) })).json();
        const previsto = r.hourly.precipitation.reduce((a, b) => a + b, 0), chance = Math.max(...r.hourly.precipitation_probability);
        s.chuva = { validade: Date.now() + 10 * 60e3, texto: `Chuva: ${fmt(r.current.precipitation)} mm nos últimos 15 min · ${fmt(previsto)} mm previstos nas próximas 3 h (até ${chance}% de chance)` };
      } catch {
        s.chuva = { validade: Date.now() + 60e3, texto: 'Previsão de chuva indisponível (sem internet?)' };
      }
    }
    if (s === selecionado) texto('chuva', s.chuva.texto);
  }

  // Dados do próprio ESP32 (/info) na aba Diagnóstico: só do sensor selecionado, a cada 5 s
  async function buscarInfo(s) {
    try {
      s.info = await (await fetch(`${s.url}/info`, { signal: AbortSignal.timeout(2000) })).json();
    } catch {
      s.info = null;  // offline, ou firmware antigo sem /info
    }
    if (s === selecionado) mostrarInfo(s);
  }
  const sinal = dbm => dbm >= -60 ? 'ótimo' : dbm >= -70 ? 'bom' : dbm >= -80 ? 'fraco' : 'muito fraco';
  function mostrarInfo({ info: i }) {
    const linhas = !i ? [['Estado', i === null ? 'sem resposta do /info' : 'carregando…']] : i.pacotesHora !== undefined ? [  // servidor.py: rádio LoRa
      ['Último pacote', ha(Date.now() - i.ultimo * 1000)],
      ['Sinal LoRa', `${i.rssi} dBm · SNR ${fmt(i.snr)} dB`],
      ['Pacotes na última hora', `${i.pacotesHora} de 3600 (${fmt(i.pacotesHora / 36, 0)}%)`],
    ] : [
      ['Chip', `${i.chip} · ${i.mhz} MHz`],
      ['IP', i.ip],
      ['Wi-Fi', `${i.ssid} · ${i.rssi} dBm (${sinal(i.rssi)})`],
      ['Ligado há', duracao(i.uptime)],
      ['Memória livre', `${fmt(i.heap / 1024, 0)} de ${fmt(i.heapTotal / 1024, 0)} KB`],
      ['MAC', i.mac],
      ['Firmware', `compilado em ${i.firmware}`],
    ];
    document.getElementById('esp').replaceChildren(...linhas.flatMap(([rotulo, valor]) => {
      const dt = document.createElement('dt'), dd = document.createElement('dd');
      dt.textContent = rotulo;
      dd.textContent = valor;
      return [dt, dd];
    }));
  }

  // Aba Pinos: o que o nó LoRa (Heltec V2) lê em cada pino, pela varredura do no_sensor.ino (pacote PI → /pinos).
  // Ordem física dos pinos com o USB pra baixo: lado PRG no furo A, lado RST no furo J, fileira 3 a 20.
  const LADO_PRG = [['GND'], ['3V3'], ['3V3'], [36, 'livre'], [37, 'livre'], [38, 'livre'], [39, 'livre'], [34, 'livre'],
    [35, 'LoRa DIO1'], [32, 'ECHO Bueiro 1'], [33, 'TRIG Bueiro 3'], [25, 'LED da placa'], [26, 'LoRa DIO0'], [27, 'LoRa MOSI'],
    [14, 'LoRa RST'], [12, 'livre'], [13, 'TRIG Bueiro 1'], [21, 'Vext (OLED)']];
  const LADO_RST = [['GND'], ['5V'], ['Vext'], ['Vext'], ['RX', 'serial USB'], ['TX', 'serial USB'], ['RST'], [0, 'botão PRG'],
    [22, 'ECHO Bueiro 2'], [19, 'LoRa MISO'], [23, 'TRIG Bueiro 2'], [18, 'LoRa NSS'], [5, 'LoRa SCK'], [15, 'OLED SCL'],
    [2, 'livre'], [4, 'OLED SDA'], [17, 'ECHO Bueiro 3'], [16, 'OLED RST']];
  const ESTADO_PINO = { A: 'preso em 3V3', B: 'preso em GND', S: 'solto' };  // A/B: algo ligado segura o pino; S: nada segura
  // Aba ESP32: a mesma varredura desenhada como a placa, pra encostar um jumper em cada furo e ver qual pino reage.
  // Pino que muda (estado, ou MUDOU_MV no ADC dos que só têm mV) fica destacado por 3 s e entra no log.
  const MUDOU_MV = 150, CURTO = { A: '3V3', B: 'GND', S: 'solto' };
  const FURO = Object.fromEntries([...LADO_PRG.map(([p], i) => [p, `A${i + 3}`]), ...LADO_RST.map(([p], i) => [p, `J${i + 3}`])]);
  const valorPino = l => l.est === 'S' ? 'solto' : l.est ? CURTO[l.est] + (l.mv !== null ? ` ${l.mv} mV` : '') : `${l.mv} mV`;
  let anterior = null;
  const mudouEm = {}, mudancas = [];
  async function buscarPinos() {
    let r;
    try {
      r = await (await fetch(`${SENSORES[0].url}/pinos`, { signal: AbortSignal.timeout(2000) })).json();
    } catch {
      r = null;
    }
    if (r && anterior && r.t > anterior.t) {
      for (const [pino, l] of Object.entries(r.pinos)) {
        const a = anterior.pinos[pino];
        if (!a || (l.est ? l.est === a.est : Math.abs(l.mv - a.mv) < MUDOU_MV)) continue;
        mudouEm[pino] = Date.now();
        mudancas.unshift(`${new Date(r.t * 1000).toLocaleTimeString('pt-BR')}  GPIO ${pino} (${FURO[pino]}): ${valorPino(a)} → ${valorPino(l)}`);
      }
      mudancas.splice(20);
    }
    if (r && !(anterior?.t > r.t)) anterior = r;
    const sem = 'Sem varredura dos pinos (nó LoRa offline, ou gateway/firmware sem o pacote PI).', hora = r && new Date(r.t * 1000).toLocaleTimeString('pt-BR');
    texto('p-estado', r ? `Varredura de ${hora} · LoRa ${r.rssi} dBm. `
      + 'ECHO com sensor ligado deve dar “preso em GND”; “solto” = o fio não chega no pino ou o sensor está sem energia. 34–39 só têm mV.'
      : sem);
    texto('pl-estado', r ? `Varredura das ${hora} · LoRa ${r.rssi} dBm · nova a cada ~1 s. Encoste um jumper do GND (ou do 3V3) em cada furo: `
      + 'o pino que reagir fica destacado e entra na lista. Nos TRIG (33, 23, 13) use só GND: são saída em LOW e 3V3 direto dá curto. '
      + 'Tracejados (LoRa, OLED, serial) não são lidos.'
      : sem);
    const itemPlaca = (furo, [pino, uso = ''], direita) => {
      const lido = r?.pinos[pino], li = document.createElement('li'), gpio = typeof pino === 'number';
      li.className = !lido ? 'fora' : lido.est ?? 'mv';
      li.classList.toggle('mudou', Date.now() - (mudouEm[pino] ?? 0) < 3000);
      li.title = gpio ? `GPIO ${pino}${uso && ' · ' + uso}` : uso;
      const v = Object.assign(document.createElement('span'), { className: 'v', textContent: lido ? valorPino(lido) : gpio ? uso : '' });
      if (lido && !lido.est) v.style.setProperty('--nivel', `${Math.min(100, lido.mv / 33)}%`);
      const partes = [Object.assign(document.createElement('small'), { textContent: furo }), Object.assign(document.createElement('b'), { textContent: pino }), v];
      li.append(...(direita ? partes.reverse() : partes));
      return li;
    };
    document.getElementById('pl-prg').replaceChildren(...LADO_PRG.map((p, i) => itemPlaca(`A${i + 3}`, p, false)));
    document.getElementById('pl-rst').replaceChildren(...LADO_RST.map((p, i) => itemPlaca(`J${i + 3}`, p, true)));
    document.getElementById('pl-log').replaceChildren(...(mudancas.length ? mudancas : ['Nada mudou ainda.']).map(t => Object.assign(document.createElement('li'), { textContent: t })));
    const linha = (furo, [pino, uso = '']) => {
      const lido = r?.pinos[pino], tr = document.createElement('tr');
      const chega = typeof pino !== 'number' ? '' : !lido ? 'não medido'
        : lido.est ? ESTADO_PINO[lido.est] + (lido.est !== 'S' && lido.mv !== null ? ` · ${lido.mv} mV` : '')
        : `${lido.mv} mV`;
      tr.classList.toggle('fora', !lido);
      for (const v of [furo, typeof pino === 'number' ? `GPIO ${pino}` : pino, uso, chega]) tr.insertCell().textContent = v;
      return tr;
    };
    document.getElementById('p-linhas').replaceChildren(...LADO_PRG.map((p, i) => linha(`A${i + 3}`, p)), ...LADO_RST.map((p, i) => linha(`J${i + 3}`, p)));
  }

  // Tabela dos sensores: clique no cabeçalho ordena, clique na linha seleciona e centraliza no mapa
  const ORDENAR = { nome: s => s.nome, nivel: s => s.leitura?.pct ?? -1, tendencia: s => s.taxa ?? -Infinity, ultima: s => s.ultimaEm ?? 0 };
  let ordem = { col: 'nivel', desc: true };
  for (const th of document.querySelectorAll('th[data-col]')) th.querySelector('button').onclick = () => {
    const col = th.dataset.col;
    ordem = { col, desc: ordem.col === col ? !ordem.desc : col !== 'nome' };
    for (const outro of document.querySelectorAll('th[data-col]')) outro.removeAttribute('aria-sort');
    th.setAttribute('aria-sort', ordem.desc ? 'descending' : 'ascending');
    renderizar();
  };

  function renderizar() {  // 1x por segundo: o que não precisa acompanhar cada leitura
    for (const s of SENSORES) s.taxa = taxa(s);

    const comLeitura = SENSORES.filter(s => s.leitura);
    const conta = rotulo => comLeitura.filter(s => s.leitura.faixa.rotulo === rotulo).length;
    const maior = comLeitura.reduce((a, s) => !a || s.leitura.pct > a.leitura.pct ? s : a, null);
    texto('k-online', `${SENSORES.filter(s => s.estado).length}/${SENSORES.length}`);
    texto('k-atencao', conta('Atenção'));
    texto('k-critico', conta('Crítico'));
    texto('k-maior', `${fmt(maior ? maior.leitura.pct : 0, 0)}%`);
    texto('k-maior-nome', maior?.nome ?? '');

    const chave = ORDENAR[ordem.col];
    const ordenados = [...SENSORES].sort((a, b) => (chave(a) < chave(b) ? -1 : chave(a) > chave(b) ? 1 : 0) * (ordem.desc ? -1 : 1));
    const tbody = document.getElementById('linhas');
    if (ordenados.some((s, i) => tbody.children[i] !== s.linha)) tbody.append(...ordenados.map(s => s.linha));
    for (const s of SENSORES) {
      const [nome, nivelTd, status, tend, ultima] = s.linha.cells;
      nome.textContent = s.nome;
      nivelTd.textContent = `${fmt(s.leitura ? s.leitura.pct : 0, 0)}%`;
      status.firstChild.textContent = s.estado === undefined ? 'Conectando…' : !s.estado ? 'Offline' : s.leitura ? s.leitura.faixa.rotulo : 'Sem leitura';
      status.firstChild.style.setProperty('--cor', s.leitura ? s.leitura.faixa.cor : 'var(--sem-leitura)');
      tend.textContent = tendencia(s)?.curta ?? '–';
      ultima.textContent = ha(s.ultimaEm);
      s.linha.classList.toggle('ativo', s === selecionado);
    }

    const s = selecionado, v = s.validas;
    if (periodo > 300) grafico.setData(dadosGrafico());
    tituloGrafico();
    texto('tendencia', tendencia(s)?.longa ?? 'Tendência: calculando (precisa de ~20 s de leituras)…');
    texto('d-dist', `${fmt(s.leitura ? s.leitura.cm : 0)} cm`);
    texto('d-ultima', ha(s.ultimaEm));
    texto('d-validas', v.length ? `${Math.round(v.filter(Boolean).length / v.length * 100)}% das últimas ${v.length}` : '–');
    texto('d-pinos', s.estado ? `ECHO (${s.estado.pinoEco ?? 32}) = ${s.estado.eco} · TRIG (${s.estado.pinoTrig ?? 33}) = ${s.estado.trig}` : '–');

    // Aba do navegador: título com os sensores em alerta, ícone na cor do maior nível; repete o bipe a cada 1 min
    const alertas = SENSORES.filter(s => s.alerta);
    document.title = alertas.length ? `⚠ Crítico: ${alertas.map(s => s.nome).join(', ')} · Bueiro Inteligente` : 'Bueiro Inteligente';
    const href = 'data:image/svg+xml,' + encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16"><circle cx="8" cy="8" r="7" fill="${maior ? maior.leitura.faixa.cor : '#8a8984'}"/></svg>`);
    const favicon = document.getElementById('favicon');
    if (favicon.href !== href) favicon.href = href;
    if (alertas.length && Date.now() - ultimoBipe > 60e3) bipe();
  }

  for (const aba of document.querySelectorAll('[role=tab]')) aba.onclick = () => {
    for (const a of document.querySelectorAll('[role=tab]')) {
      a.setAttribute('aria-selected', a === aba);
      document.getElementById(a.getAttribute('aria-controls')).hidden = a !== aba;
    }
  };

  let ciclo;
  function modoTV(ligar) {
    document.body.classList.toggle('tv', ligar);
    texto('tv', ligar ? 'Sair do modo TV' : 'Modo TV');
    if (ligar) document.documentElement.requestFullscreen?.().catch(() => {});  // iPhone não tem tela cheia: fica só o layout
    else if (document.fullscreenElement) document.exitFullscreen();
    clearInterval(ciclo);
    if (ligar && SENSORES.length > 1) ciclo = setInterval(() => selecionar(SENSORES[(SENSORES.indexOf(selecionado) + 1) % SENSORES.length], true), 15000);
    grafico.setSize({ width: elGrafico.clientWidth, height: alturaGrafico() });
  }
  document.getElementById('tv').onclick = () => modoTV(!document.body.classList.contains('tv'));
  document.addEventListener('fullscreenchange', () => { if (!document.fullscreenElement && document.body.classList.contains('tv')) modoTV(false); });

  // CSV do período escolhido no gráfico, todos os sensores. Ponto e vírgula + vírgula decimal: abre direto no Excel em português.
  document.getElementById('csv').onclick = () => {
    const linhas = ['sensor;horario;distancia_cm;agua_cm;pct_cheio'], num = (v, casas) => v === null ? '' : fmt(v, casas);
    for (const s of SENSORES) {
      const r = serie(s);
      r.t.forEach((t, i) => linhas.push([s.nome, new Date(t * 1000).toLocaleString('pt-BR'), num(r.dist[i]), num(r.agua[i]),
        num(r.agua[i] === null ? null : r.agua[i] / s.cheio * 100, 0)].join(';')));
    }
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob(['﻿' + linhas.join('\n')], { type: 'text/csv' }));
    a.download = `bueiro-${new Date().toLocaleString('sv').slice(0, 16).replace(' ', '_').replace(':', 'h')}.csv`;  // 'sv' = AAAA-MM-DD hh:mm local
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  };

  async function buscar(s) {
    try {
      atualizar(s, await (await fetch(`${s.url}/estado?s=${s.canal ?? 0}`, { signal: AbortSignal.timeout(2000) })).json());
    } catch {
      atualizar(s, null);
    }
    setTimeout(() => buscar(s), 100);
  }

  for (const s of SENSORES) {
    Object.assign(s, { hist: { t: [], agua: [], dist: [] }, validas: [], ultimoLog: '', alerta: false, taxa: null });
    s.marcador = L.marker([s.lat, s.lng], { icon: icone, title: s.nome }).addTo(mapa)
      .bindTooltip(s.nome, { permanent: true, direction: 'right', offset: [16, 0] })
      .on('click keypress', () => selecionar(s));
    s.linha = document.createElement('tr');
    s.linha.tabIndex = 0;
    s.linha.innerHTML = '<td></td><td></td><td><span class="ponto"></span></td><td></td><td></td>';
    s.linha.onclick = () => selecionar(s, true);
    s.linha.onkeydown = e => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); selecionar(s, true); } };
  }
  criarGrafico();
  selecionar(SENSORES[0]);
  SENSORES.forEach(buscar);
  SENSORES.forEach(buscarHistorico);
  setInterval(() => SENSORES.forEach(buscarHistorico), 60e3);  // um ponto novo por minuto
  setInterval(renderizar, 1000);
  setInterval(() => buscarChuva(selecionado), 60e3);
  setInterval(() => buscarInfo(selecionado), 5000);
  setInterval(() => document.getElementById('pinos').hidden && document.getElementById('placa').hidden || buscarPinos(), 300);
</script>
</body>
</html>
)html";
