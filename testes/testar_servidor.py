# Uso: python testes/testar_servidor.py
"""Executa os testes do servidor.py sem Docker: troca o psycopg por um banco em memória e sobe o Handler real."""
import io, json, os, sys, threading, time, types, urllib.request, urllib.error, statistics
from http.server import ThreadingHTTPServer

PROJ = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sensor')
sys.path.insert(0, PROJ)
sys.modules['psycopg'] = types.ModuleType('psycopg')
os.environ['TOKEN'] = 'token-de-teste'
import servidor  # noqa: E402

resultados = []
def caso(nome, ok, detalhe=''):
    resultados.append((nome, bool(ok), detalhe))

# 1) testes de unidade embutidos no servidor.py (mesmas asserções do bloco __main__)
src = open(os.path.join(PROJ, 'servidor.py'), encoding='utf-8').read()
bloco = src.split("if __name__ == '__main__':\n", 1)[1].split('    # ponytail')[0]
n_assert = bloco.count('assert ')
try:
    exec('\n'.join(l[4:] for l in bloco.splitlines()), vars(servidor))
    caso('Asserções de unidade do servidor.py (ler_pacote/ler_pinos)', True, f'{n_assert} asserções e 10 pacotes inválidos rejeitados')
except AssertionError as e:
    caso('Asserções de unidade do servidor.py', False, str(e))

# 2) banco em memória no lugar do PostgreSQL
linhas = []
class Cursor:
    def __init__(s, r): s.r = r
    def fetchone(s): return s.r[0] if s.r else None
    def fetchall(s): return s.r
def sql(q, args=()):
    if q.startswith('insert'):
        agora = time.time()
        for i in range(0, len(args), 7):
            linhas.append((agora,) + tuple(args[i:i + 7]))
        return Cursor([])
    if 'order by em desc limit 1' in q:
        rs = [l for l in linhas if l[1] == args[0]]
        return Cursor([(rs[-1][0], rs[-1][2], rs[-1][3], rs[-1][4], rs[-1][5])] if rs else [])
    if 'group by 1' in q:
        return Cursor([])
    if q.startswith('select count(*)'):  # /banco.json
        return Cursor([(len(linhas), linhas[0][0], linhas[-1][0])] if linhas else [(0, None, None)])
    if 'limit 20' in q:
        return Cursor([(l[0],) + l[2:] for l in reversed(linhas) if l[1] == args[0]][:20])
    return Cursor([(None, 0, None, None)])
servidor.sql = sql

srv = ThreadingHTTPServer(('127.0.0.1', 8091), servidor.Handler)
threading.Thread(target=srv.serve_forever, daemon=True).start()
BASE = 'http://127.0.0.1:8091'

def post(corpo, token='token-de-teste'):
    h = {'Content-Type': 'text/plain'}
    if token is not None: h['X-Token'] = token
    try:
        return urllib.request.urlopen(urllib.request.Request(BASE + '/leituras', corpo.encode(), h), timeout=3).status
    except urllib.error.HTTPError as e:
        return e.code

def get(rota):
    with urllib.request.urlopen(BASE + rota, timeout=3) as r:
        return r.status, r.read()

caso('POST com pacote válido é aceito', post('BI,12.5,,,1.62,011,111,-80,9.0') == 204, '204 No Content')
caso('Pacote válido grava 3 linhas (uma por bueiro)', len(linhas) == 3, f'{len(linhas)} linhas')
caso('POST sem X-Token é recusado', post('BI,12.5,,,1.62,011,111,-80,9.0', None) == 401, '401')
caso('POST com token errado é recusado', post('BI,12.5,,,1.62,011,111,-80,9.0', 'x') == 401, '401')
caso('Pacote com campo não numérico é recusado', post('BI,abc,,,1.62,011,111,-80,9.0') == 400, '400')
caso('Pacote com NaN é recusado', post('BI,nan,,,1.62,011,111,-80,9.0') == 400, '400')
caso('Pacote com número errado de campos é recusado', post('BI,12.5,,,1.62,011,111') == 400, '400')
caso('Corpo acima de 200 bytes é recusado', post('BI,' + '1' * 250) == 400, '400')
caso('Pacote inválido não grava nada', len(linhas) == 3, f'{len(linhas)} linhas')
st, corpo = get('/estado?s=0')
e = json.loads(corpo)
caso('/estado devolve a última leitura do bueiro', st == 200 and e['cm'] == 12.5 and e['turb'] == 1.62, corpo.decode()[:60])
st, corpo = get('/estado?s=1')
caso('/estado de bueiro sem distância válida devolve cm nulo', json.loads(corpo)['cm'] is None, corpo.decode()[:60])
linhas[:] = [(time.time() - 11,) + l[1:] for l in linhas]
st, corpo = get('/estado?s=0')
caso('Bueiro sem leitura há mais de 10 s aparece offline', corpo == b'null', corpo.decode())
st, corpo = get('/historico?s=0')
h = json.loads(corpo)
caso('/historico devolve 1440 médias por minuto', st == 200 and len(h['cm']) == 1440 and h['intervalo'] == 60, f"{len(h['cm'])} posições")
st, corpo = get('/')
caso('/ serve o painel', st == 200 and b'Bueiro Inteligente' in corpo, f'{len(corpo)} bytes')
st, corpo = get('/maquete')
caso('/maquete serve a maquete', st == 200 and b'Maquete' in corpo, f'{len(corpo)} bytes')
st, corpo = get('/banco')
caso('/banco serve a tela do banco de dados', st == 200 and b'Banco de dados' in corpo, f'{len(corpo)} bytes')
st, corpo = get('/banco.json?s=0')
b = json.loads(corpo)
caso('/banco.json devolve total e últimas linhas do sensor', st == 200 and b['total'] == len(linhas) and 0 < len(b['linhas']) <= 20
     and b['linhas'][0][0] >= b['linhas'][-1][0] and len(b['linhas'][0]) == 7, f"total {b['total']}, {len(b['linhas'])} linhas")

# 3) tempo de resposta: 200 POST + 200 GET /estado
tp, tg = [], []
for i in range(200):
    a = time.perf_counter(); post(f'BI,{10 + i % 5}.0,,,1.70,011,111,-80,9.0'); tp.append((time.perf_counter() - a) * 1000)
    a = time.perf_counter(); get('/estado?s=0'); tg.append((time.perf_counter() - a) * 1000)
def p95(v): return sorted(v)[int(len(v) * 0.95) - 1]
srv.shutdown()

for nome, ok, det in resultados:
    print(('OK  ' if ok else 'FALHOU ') + nome + ' | ' + det)
print(f'POST /leituras: media {statistics.mean(tp):.1f} ms, p95 {p95(tp):.1f} ms, max {max(tp):.1f} ms')
print(f'GET /estado: media {statistics.mean(tg):.1f} ms, p95 {p95(tg):.1f} ms, max {max(tg):.1f} ms')
print(f'{sum(ok for _, ok, _ in resultados)}/{len(resultados)} casos aprovados')
