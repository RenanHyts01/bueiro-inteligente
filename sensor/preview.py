# Prévia da página sem o ESP32: serve o HTML de pagina.h, um /estado com água simulada (ruído e ~3% de
# leituras perdidas) e um /historico de 24 h. Uso: python3 sensor/preview.py [--sensores N]
# e abra http://localhost:8000. --sensores N põe N sensores falsos a mais no mapa (só na prévia).
import argparse, json, math, random, re, time
from urllib.parse import parse_qs, urlsplit
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

PROFUNDIDADE = 15.5  # igual ao 'Bueiro 1' em pagina.h
CICLO_S = 180


def pagina(extras):
    html = re.search(r'R"html\((.*)\)html"', Path(__file__).with_name('pagina.h').read_text(encoding='utf-8'), re.S).group(1)
    falsos = ''.join(
        f"    {{ nome: 'Simulado {i}', lat: {-22.62847 + i * 0.004}, lng: {-43.89821 + i * 0.003}, url: '/s{i}', profundidade: {PROFUNDIDADE} }},\n"
        for i in range(2, extras + 2))
    return html.replace('const SENSORES = [\n', 'const SENSORES = [\n' + falsos, 1)


def distancia(n, t, rapida=True):
    # onda lenta (6 h, aparece no gráfico de 24 h) + onda rápida (CICLO_S, mexe a tendência ao vivo;
    # fica de fora do histórico porque a média por minuto do ESP32 quase apaga ela)
    pct = 0.45 - 0.4 * math.cos(2 * math.pi * t / 21600 + n * 1.3) + rapida * 0.1 * math.sin(2 * math.pi * t / CICLO_S + n)
    return round(PROFUNDIDADE * (1 - min(0.97, max(0, pct))) + random.gauss(0, 0.15), 1)


def estado(n):
    cm = None if random.random() < 0.03 else distancia(n, time.time())
    return {'cm': cm, 'turb': round(1.5 + 0.3 * math.sin(time.time() / 20 + n) + random.gauss(0, 0.01), 2), 'eco': 0, 'trig': 1}


def historico(n):  # como se o ESP32 estivesse ligado há 24 h; ~1% dos minutos sem leitura
    agora = time.time()
    idade = agora % 60
    cm = [None if random.random() < 0.01 else distancia(n, agora - idade - (1439 - k) * 60 - 30, False) for k in range(1440)]
    return {'intervalo': 60, 'idade': int(idade), 'cm': cm}


LIB = Path(__file__).with_name('lib')
TIPOS = {'.js': 'text/javascript', '.css': 'text/css'}


def lib_arquivo(caminho):
    """'/lib/leaflet.js' → (bytes, tipo) da cópia local do Leaflet/uPlot, ou None. Só nomes da pasta lib, sem subpastas."""
    if not caminho.startswith('/lib/'):
        return None
    nome = caminho[5:]
    arq = LIB / nome
    if '/' in nome or '\\' in nome or nome.startswith('.') or arq.suffix not in TIPOS or not arq.is_file():
        return None
    return arq.read_bytes(), TIPOS[arq.suffix] + '; charset=utf-8'


INICIO = time.time()


def info(n):
    return {'chip': 'ESP32-D0WDQ6 v1.1', 'mhz': 240, 'ip': f'192.168.0.{100 + n}', 'mac': f'24:0A:C4:00:00:{n:02X}',
            'ssid': 'Prévia', 'rssi': random.randint(-75, -55), 'uptime': int(time.time() - INICIO) + 3600,
            'heap': random.randint(200_000, 210_000), 'heapTotal': 327_680, 'firmware': 'prévia'}


def pinos():  # varredura falsa (abas Pinos e ESP32): o 12 alterna solto/3V3 a cada 4 s, como um jumper encostando
    t = int(time.time())
    lidos = {p: {'mv': 142, 'est': None} for p in (36, 38, 39, 34)}
    lidos[37] = {'mv': 1328, 'est': None}
    lidos.update({p: {'mv': None, 'est': 'S'} for p in (32, 33, 25, 2, 22, 23, 17)})
    lidos[12] = {'mv': 3150, 'est': 'A'} if t // 4 % 2 else {'mv': None, 'est': 'S'}
    lidos[13] = {'mv': 450, 'est': 'B'}
    lidos[0] = {'mv': 3117, 'est': 'A'}
    return {'t': t, 'pinos': lidos, 'rssi': -87, 'snr': 9.5}


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        url = urlsplit(self.path)
        if url.path == '/':
            corpo, tipo = pagina(self.server.extras).encode(), 'text/html; charset=utf-8'  # relê a cada F5
        elif url.path == '/maquete':
            corpo, tipo = Path(__file__).with_name('maquete.html').read_bytes(), 'text/html; charset=utf-8'
        elif lib_arquivo(url.path):
            corpo, tipo = lib_arquivo(url.path)
        elif url.path == '/pinos':
            corpo, tipo = json.dumps(pinos()).encode(), 'application/json'
        elif url.path.endswith(('/estado', '/historico', '/info')):
            # '/s3/estado' → sensor falso 3; '/estado?s=1' → canal 1 do ESP32; os dois somam pra variar a simulação
            prefixo, _, rota = url.path.rpartition('/')
            n = (int(prefixo[2:]) if prefixo.startswith('/s') else 0) + int(parse_qs(url.query).get('s', ['0'])[0])
            corpo, tipo = json.dumps({'estado': estado, 'historico': historico, 'info': info}[rota](n)).encode(), 'application/json'
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header('Content-Type', tipo)
        self.end_headers()
        self.wfile.write(corpo)

    def log_message(self, *_):
        pass


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--sensores', type=int, default=0)
    p.add_argument('--porta', type=int, default=8000)
    a = p.parse_args()
    servidor = ThreadingHTTPServer(('localhost', a.porta), Handler)
    servidor.extras = a.sensores
    print(f'Abra http://localhost:{a.porta}')
    servidor.serve_forever()
