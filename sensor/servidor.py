# Servidor do painel com Postgres: o gateway LoRa (Heltec V4, gateway.ino) faz POST /leituras com cada pacote do
# nó (Heltec V2, no_sensor.ino); aqui grava no banco e serve a página de pagina.h com as mesmas rotas que o ESP32
# servia (/estado?s=N, /historico?s=N, /info), então a página não muda. Sobe junto com o banco:
#   docker compose up --build   → http://localhost:8080 (e http://IP_DO_COMPUTADOR:8080 pro gateway)
# POST /leituras exige o header X-Token igual ao TOKEN do .env (o gateway manda o de gateway/secrets.h). Header próprio
# também barra CSRF: o navegador não manda X-Token pra outro site sem preflight, e aqui não tem OPTIONS.
import hmac, json, math, os, time
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit
import psycopg
from preview import pagina

N = 3
PINOS = [(32, 33), (22, 23), (17, 13)]  # (ECHO, TRIG) de cada ultrassom: igual ao no_sensor.ino, só pra aba Diagnóstico
OFFLINE_S = 10  # sem pacote há mais que isso, /estado devolve null e a página mostra offline (o nó manda 1 por segundo)

conn = None


def sql(q, args=()):  # reconecta se o banco caiu/reiniciou
    global conn
    if conn is None or conn.closed:
        conn = psycopg.connect(os.environ['DATABASE_URL'], autocommit=True)
    return conn.execute(q, args)


def ler_pacote(corpo):
    """'BI,33.1,,12.0,1.80,011,111,-87,9.5' → linhas (sensor, cm, turb, eco, trig, rssi, snr). ValueError se vier lixo."""
    p = corpo.strip().split(',')
    if len(p) != 9 or p[0] != 'BI' or any(len(b) != N or set(b) - {'0', '1'} for b in p[5:7]):
        raise ValueError(corpo)
    turb, rssi, snr = float(p[4]), int(p[7]), float(p[8])
    cm = [float(x) if x else None for x in p[1:4]]
    if not all(math.isfinite(v) for v in [turb, snr] + [c for c in cm if c is not None]):
        raise ValueError(corpo)  # nan/inf viraria NaN no JSON do /estado e a página acharia que está offline
    return [(i, cm[i], turb, int(p[5][i]), int(p[6][i]), rssi, snr) for i in range(N)]


class Handler(BaseHTTPRequestHandler):
    timeout = 5  # s: conexão parada não prende uma thread pra sempre
    def responder(self, status, corpo=None, tipo='application/json'):
        self.send_response(status)
        if corpo is not None:
            self.send_header('Content-Type', tipo)
        self.end_headers()
        if corpo is not None:
            self.wfile.write(corpo if isinstance(corpo, bytes) else json.dumps(corpo).encode())

    def do_POST(self):
        if self.path != '/leituras':
            return self.send_error(404)
        if not hmac.compare_digest(self.headers.get('X-Token', '').encode(), os.environ['TOKEN'].encode()):
            return self.send_error(401, 'token errado')
        try:
            n = int(self.headers.get('Content-Length', 0))
            if not 0 < n <= 200:  # negativo viraria read(-1): lê até a conexão fechar
                raise ValueError(n)
            linhas = ler_pacote(self.rfile.read(n).decode())
        except (ValueError, UnicodeDecodeError):
            return self.send_error(400, 'pacote inválido')
        sql('insert into leitura (sensor, cm, turb, eco, trig, rssi, snr) values ' + ', '.join(['(%s, %s, %s, %s, %s, %s, %s)'] * N),
            [v for linha in linhas for v in linha])
        self.responder(204)

    def do_GET(self):
        url = urlsplit(self.path)
        try:
            s = min(max(int(parse_qs(url.query).get('s', ['0'])[0]), 0), N - 1)
        except ValueError:
            s = 0
        if url.path == '/':
            self.responder(200, pagina(0).encode(), 'text/html; charset=utf-8')
        elif url.path == '/maquete':  # 3 bueiros + córrego por baixo (sensor/maquete.html)
            self.responder(200, Path(__file__).with_name('maquete.html').read_bytes(), 'text/html; charset=utf-8')
        elif url.path == '/estado':
            r = sql('select extract(epoch from em), cm, turb, eco, trig from leitura where sensor = %s order by em desc limit 1', (s,)).fetchone()
            if not r or time.time() - float(r[0]) > OFFLINE_S:
                return self.responder(200, b'null')  # a página trata null como offline
            t, cm, turb, eco, trig = r
            # t: a página ignora a busca se a leitura for a mesma da anterior (busca a 10 Hz, pacote chega a 1 Hz)
            self.responder(200, {'t': float(t), 'cm': cm, 'turb': turb, 'eco': eco, 'trig': trig, 'pinoEco': PINOS[s][0], 'pinoTrig': PINOS[s][1]})
        elif url.path == '/historico':  # mesmo formato do ESP32: média por minuto das últimas 24 h, null = minuto sem leitura
            agora = time.time()
            fim = int(agora // 60)  # minuto atual, ainda aberto: fica de fora
            medias = dict(sql('select floor(extract(epoch from em) / 60)::bigint, avg(cm) from leitura where sensor = %s and cm is not null'
                              ' and em >= to_timestamp(%s) and em < to_timestamp(%s) group by 1', (s, (fim - 1440) * 60, fim * 60)).fetchall())
            cm = [round(medias[m], 1) if m in medias else None for m in range(fim - 1440, fim)]
            self.responder(200, {'intervalo': 60, 'idade': int(agora - fim * 60), 'cm': cm})
        elif url.path == '/info':  # rádio LoRa em vez dos dados do ESP32 (o nó no bueiro não tem Wi-Fi)
            r = sql("select extract(epoch from now() - max(em)), count(*) filter (where em > now() - interval '1 hour'),"
                    " (array_agg(rssi order by em desc))[1], (array_agg(snr order by em desc))[1]"
                    " from leitura where sensor = 0 and em > now() - interval '1 day'").fetchone()
            self.responder(200, None if r[0] is None else {'ultimo': float(r[0]), 'pacotesHora': r[1], 'rssi': r[2], 'snr': r[3]})
        else:
            self.send_error(404)

    def log_message(self, *_):
        pass


if __name__ == '__main__':
    assert ler_pacote('BI,33.1,,12.0,1.80,011,111,-87,9.5\n')[1] == (1, None, 1.8, 1, 1, -87, 9.5)
    for lixo in ('BI,1,2,3,1.8,011,111,-87', 'XX,1,2,3,1.8,011,111,-87,9', 'BI,1,2,3,1.8,021,111,-87,9', 'BI,a,2,3,1.8,011,111,-87,9', 'BI,nan,2,3,1.8,011,111,-87,9', 'BI,1,2,3,inf,011,111,-87,9'):
        try:
            ler_pacote(lixo)
            raise AssertionError(lixo)
        except ValueError:
            pass
    # ponytail: tabela única, 3 linhas por segundo (~260 mil/dia); apague ou resuma o antigo quando o disco pesar
    sql('create table if not exists leitura (em timestamptz not null default now(), sensor smallint not null, cm real,'
        ' turb real, eco smallint, trig smallint, rssi smallint, snr real)')
    sql('create index if not exists leitura_sensor_em on leitura (sensor, em)')
    print('Abra http://localhost:8080', flush=True)
    ThreadingHTTPServer(('', 8080), Handler).serve_forever()
