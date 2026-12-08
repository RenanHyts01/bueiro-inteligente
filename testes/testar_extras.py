# Uso: python testes/testar_extras.py   (requer pip install pyserial)
"""Testes dos ajustes de dezembro/2026: modo sem Docker, painel sem internet, leitura UTF-8 no Windows e o
formato exato que o no_sensor.ino imprime, inclusive o pior caso do pacote de pinos."""
import json, os, socket, subprocess, sys, threading, time, types, urllib.error, urllib.request

PROJ = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(PROJ, 'sensor'), os.path.join(PROJ, 'gateway')]
sys.modules.setdefault('psycopg', types.ModuleType('psycopg'))
import placa_falsa  # noqa: E402
from ponte_usb import tratar  # noqa: E402

ok = []
def caso(nome, cond, det=''):
    ok.append(bool(cond)); print(('OK  ' if cond else 'FALHOU ') + nome, '|', det, flush=True)

# 1) pagina.h lida como UTF-8 mesmo num Windows configurado em cp1252 (sem o modo UTF-8 do Python)
cod = ("import pathlib, sys; orig = pathlib.Path.read_text\n"
       "def como_windows(self, encoding=None, errors=None, **k):\n"
       "    return orig(self, encoding or 'cp1252', errors)\n"  # Windows sem modo UTF-8 usa cp1252
       "pathlib.Path.read_text = como_windows\n"
       f"sys.path.insert(0, {os.path.join(PROJ, 'sensor')!r}); import preview; h = preview.pagina(0)\n"
       "print('Diagnóstico' in h and 'Ã' not in h)")
r = subprocess.run([sys.executable, '-c', cod], capture_output=True, text=True, encoding='utf-8')
caso('pagina.h lida corretamente com o Windows em cp1252', r.stdout.strip() == 'True', (r.stdout + r.stderr).strip()[-80:])

# 2) formato do firmware: pior caso do pacote PI cabe nos 200 bytes e passa na validação
import servidor  # noqa: E402
pi = tratar(placa_falsa.linha_pi(pior_caso=True))
caso('pacote PI no pior caso cabe no limite de 200 bytes', len(pi.encode()) <= 200, f'{len(pi.encode())} bytes')
caso('pacote PI no pior caso passa na validação', len(servidor.ler_pinos(pi)[0]) == 15)
bi = tratar(placa_falsa.linha_bi(12.5, 1.62), simular=True)
caso('pacote BI do firmware com simulador cabe em 60 bytes', len(bi.encode()) < 60, f'{bi} ({len(bi)} bytes)')
caso('mensagem de início do firmware é ignorada pela ponte', tratar('Bueiro Inteligente: no_sensor iniciado') is None)

# 3) modo sem Docker: servidor_memoria.py + ponte real + linhas iguais às do firmware
PORTA = 8097
URL = f'http://127.0.0.1:{PORTA}'
env = dict(os.environ, PYTHONUTF8='1', PORTA=str(PORTA))
env.pop('TOKEN', None)  # o modo memória lê o TOKEN do .env, como a ponte
srv = subprocess.Popen([sys.executable, '-u', os.path.join(PROJ, 'sensor', 'servidor_memoria.py')], env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
caso('servidor_memoria.py sobe sem Docker', 'Modo memória' in srv.stdout.readline())

placa = socket.socket(); placa.bind(('127.0.0.1', 0)); placa.listen(1)
ENVIO = placa_falsa.linha_boot() + [x for cm in (14.0, 13.9, 14.1) for x in (placa_falsa.linha_bi(cm, 1.30), placa_falsa.linha_pi())]
def alimentar():
    con, _ = placa.accept()
    for l in ENVIO:
        con.sendall((l + '\r\n').encode()); time.sleep(0.15)
    time.sleep(1.5); con.close()
threading.Thread(target=alimentar, daemon=True).start()
ponte = subprocess.Popen([sys.executable, os.path.join(PROJ, 'gateway', 'ponte_usb.py'),
                          f'socket://127.0.0.1:{placa.getsockname()[1]}', '--url', URL + '/leituras'],
                         env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
time.sleep(len(ENVIO) * 0.15 + 1.0)
ponte.kill(); saida = ponte.communicate()[0]

def get(rota):
    try:
        with urllib.request.urlopen(URL + rota, timeout=3) as r:
            return r.status, r.headers.get('Content-Type', ''), r.read()
    except urllib.error.HTTPError as e:
        return e.code, '', b''

caso('ponte sem erros no modo memória', '→' not in saida, saida.strip().splitlines()[-1] if saida.strip() else 'sem saída')
st, _, c = get('/estado?s=0'); e = json.loads(c)
caso('/estado no modo memória devolve a leitura real', e and e['cm'] == 14.1 and e['turb'] == 1.3, c.decode()[:60])
st, _, c = get('/estado?s=1')
caso('/estado do Bueiro 2 (simulado) no modo memória', json.loads(c) is not None)
st, _, c = get('/historico?s=0'); h = json.loads(c)
caso('/historico no modo memória tem 1440 posições', len(h['cm']) == 1440)
st, _, c = get('/info'); i = json.loads(c)
caso('/info no modo memória', i and i['pacotesHora'] == 3, c.decode())
st, _, c = get('/pinos')
caso('/pinos no modo memória', st == 200 and len(json.loads(c)['pinos']) == 15)

# 4) painel sem internet: cópias locais do Leaflet e do uPlot
st, _, c = get('/')
caso('painel tem o plano B para CDN fora do ar', b"/lib/leaflet.js" in c and b"/lib/uPlot.iife.min.js" in c)
for arq, tipo, marca in (('leaflet.js', 'text/javascript', b'Leaflet'), ('leaflet.css', 'text/css', b'.leaflet-'),
                         ('uPlot.iife.min.js', 'text/javascript', b'uPlot'), ('uPlot.min.css', 'text/css', b'.uplot')):
    st, t, c = get('/lib/' + arq)
    caso(f'/lib/{arq} servido localmente', st == 200 and t.startswith(tipo) and marca in c, f'{len(c)} bytes, {t}')
for ruim in ('/lib/../servidor.py', '/lib/%2e%2e/servidor.py', '/lib/LICENSE-leaflet.txt', '/lib/.env'):
    st, _, _ = get(ruim)
    caso(f'{ruim} não é servido', st == 404, str(st))

srv.kill(); srv.communicate()
print(f'{sum(ok)}/{len(ok)} casos aprovados')
sys.exit(0 if all(ok) else 1)
