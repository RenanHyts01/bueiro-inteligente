# Uso: python testes/testar_integracao.py   (requer pip install pyserial "psycopg[binary]")
"""Teste de integração com PostgreSQL de verdade: placa falsa (socket) → ponte_usb.py → servidor.py → banco.

Usa um banco separado, bueiro_teste, criado e apagado pelo próprio teste: não mexe nas leituras reais.
Com o Docker rodando (docker compose up -d), o banco do projeto já atende em 127.0.0.1:5432.
Outro endereço: defina BANCO_TESTE=postgresql://usuario:senha@host:porta (sem o nome do banco)."""
import json, os, socket, statistics, subprocess, sys, threading, time, urllib.error, urllib.request

PROJ = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import placa_falsa  # noqa: E402

try:
    import psycopg
except ImportError:
    sys.exit('Falta o psycopg: pip install "psycopg[binary]"')

BASE_PG = os.environ.get('BANCO_TESTE', 'postgresql://bueiro:bueiro@127.0.0.1:5432')
PORTA = 8095
URL = f'http://127.0.0.1:{PORTA}'
# o servidor de teste usa o mesmo token do .env, que é o que a ponte_usb.py lê
TOKEN = next(l.split('=', 1)[1].strip() for l in open(os.path.join(PROJ, '.env'), encoding='utf-8-sig') if l.startswith('TOKEN='))

try:
    adm = psycopg.connect(BASE_PG + '/postgres', autocommit=True, connect_timeout=3)
except psycopg.OperationalError as e:
    print('IGNORADO: PostgreSQL não respondeu em', BASE_PG, '→ suba o banco com: docker compose up -d')
    print(str(e).strip().splitlines()[0])
    sys.exit(0)
adm.execute('drop database if exists bueiro_teste')
adm.execute('create database bueiro_teste')
DB = BASE_PG + '/bueiro_teste'

ok = []
def caso(nome, cond, det=''):
    ok.append(bool(cond)); print(('OK  ' if cond else 'FALHOU ') + nome, '|', det, flush=True)

def post(corpo, token=TOKEN):
    try:
        return urllib.request.urlopen(urllib.request.Request(URL + '/leituras', corpo.encode(),
                                      {'Content-Type': 'text/plain', 'X-Token': token}), timeout=3).status
    except urllib.error.HTTPError as e:
        return e.code
    except OSError:
        return 'conexão perdida'

def get(rota):
    with urllib.request.urlopen(URL + rota, timeout=3) as r:
        return r.status, r.read()

env = dict(os.environ, PYTHONUTF8='1', DATABASE_URL=DB, TOKEN=TOKEN, PORTA=str(PORTA))
srv = subprocess.Popen([sys.executable, '-u', os.path.join(PROJ, 'sensor', 'servidor.py')], env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
pronto = srv.stdout.readline()
caso('servidor.py sobe com o PostgreSQL e cria a tabela', 'Abra' in pronto, pronto.strip())
db = psycopg.connect(DB, autocommit=True)

# 1) ponta a ponta com a ponte real e linhas iguais às do firmware
placa = socket.socket(); placa.bind(('127.0.0.1', 0)); placa.listen(1)
ENVIO = placa_falsa.linha_boot() + [x for cm in (12.5, 12.4, None, 12.6, 12.5)
                                    for x in (placa_falsa.linha_bi(cm, 1.62), placa_falsa.linha_pi())]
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
ponte.kill()
saida = ponte.communicate()[0]
erros = [l for l in saida.splitlines() if '→' in l]
caso('ponte repassou tudo sem erro', not erros, erros[0] if erros else f'{len(saida.splitlines())} linhas impressas')

linhas = db.execute('select sensor, cm, turb, eco, trig, rssi, snr from leitura order by em, sensor').fetchall()
caso('5 pacotes BI viraram 15 linhas no PostgreSQL', len(linhas) == 15, f'{len(linhas)} linhas')
b1 = [l for l in linhas if l[0] == 0]
caso('Bueiro 1 gravado com as leituras reais', [l[1] for l in b1] == [12.5, 12.4, None, 12.6, 12.5]
     and all(abs(l[2] - 1.62) < 1e-6 for l in b1), str([l[1] for l in b1]))
caso('Bueiros 2 e 3 gravados pelo simulador', sum(l[1] is not None for l in linhas if l[0] > 0) >= 8)
caso('campos de rádio gravados como 0 na ligação USB', all(l[5] == 0 and l[6] == 0 for l in linhas))

st, c = get('/estado?s=0'); e = json.loads(c)
caso('/estado?s=0 devolve a última leitura do banco', e and e['cm'] == 12.5 and abs(e['turb'] - 1.62) < 1e-6, c.decode()[:70])
st, c = get('/pinos'); pi = json.loads(c)
caso('/pinos mostra a varredura dos 15 pinos', pi and len(pi['pinos']) == 15, f"{len(pi['pinos']) if pi else 0} pinos")
st, c = get('/info'); i = json.loads(c)
caso('/info conta os pacotes da última hora', i and i['pacotesHora'] == 5 and i['ultimo'] < 10, c.decode())

# 2) histórico de 24 h com dados antigos inseridos direto no banco
db.execute("insert into leitura (em, sensor, cm, turb, eco, trig, rssi, snr) select now() - make_interval(mins => m), 0, 10 + (m % 3), 1.6, 0, 1, 0, 0"
           " from generate_series(2, 1430) m")
db.execute("insert into leitura (em, sensor, cm, turb, eco, trig, rssi, snr) values (now() - interval '2 minutes', 0, 14, 1.6, 0, 1, 0, 0)")
st, c = get('/historico?s=0'); h = json.loads(c)
preenchidos = [v for v in h['cm'] if v is not None]
caso('/historico devolve 1440 minutos com médias do banco', len(h['cm']) == 1440 and len(preenchidos) >= 1400,
     f'{len(preenchidos)} minutos com dado')
valores_validos = all(v in (10.0, 11.0, 12.0) or 10 <= v <= 14 for v in preenchidos)
caso('médias por minuto calculadas pelo banco (avg)', valores_validos and any(v not in (10.0, 11.0, 12.0) for v in preenchidos),
     'minuto com 2 leituras virou média')

# 3) offline: Bueiro 3 só com leitura de 20 s atrás
db.execute('delete from leitura where sensor = 2')
db.execute("insert into leitura (em, sensor, cm, turb, eco, trig, rssi, snr) values (now() - interval '20 seconds', 2, 9, null, 0, 1, 0, 0)")
st, c = get('/estado?s=2')
caso('bueiro sem leitura há mais de 10 s aparece offline', c == b'null', c.decode())

# 4) validação e token com o banco real
antes = db.execute('select count(*) from leitura').fetchone()[0]
caso('token errado recusado (401)', post('BI,10.0,,,1.60,011,111,0,0', 'errado') == 401)
caso('pacote inválido recusado (400)', post('BI,nan,,,1.60,011,111,0,0') == 400)
caso('nada gravado pelos pacotes recusados', db.execute('select count(*) from leitura').fetchone()[0] == antes)

# 5) reconexão: derruba a conexão do servidor com o banco (como num reinício do PostgreSQL)
db.execute("select pg_terminate_backend(pid) from pg_stat_activity where datname = 'bueiro_teste' and pid <> pg_backend_pid()")
tentativas = [post('BI,11.0,,,1.60,011,111,0,0') for _ in range(3)]
caso('servidor reconecta sozinho ao banco sem perder a requisição', tentativas == [204, 204, 204], f'respostas: {tentativas}')

# 6) tempo de resposta com o PostgreSQL (o teste do TCC usou banco em memória)
tp, tg = [], []
for k in range(200):
    a = time.perf_counter(); post(f'BI,{10 + k % 5}.0,,,1.70,011,111,0,0'); tp.append((time.perf_counter() - a) * 1000)
    a = time.perf_counter(); get('/estado?s=0'); tg.append((time.perf_counter() - a) * 1000)
p95 = lambda v: sorted(v)[int(len(v) * 0.95) - 1]
caso('POST /leituras com PostgreSQL abaixo de 50 ms no p95', p95(tp) < 50,
     f'média {statistics.mean(tp):.1f} ms, p95 {p95(tp):.1f} ms, máx {max(tp):.1f} ms')
caso('GET /estado com PostgreSQL abaixo de 50 ms no p95', p95(tg) < 50,
     f'média {statistics.mean(tg):.1f} ms, p95 {p95(tg):.1f} ms, máx {max(tg):.1f} ms')

srv.kill(); srv.communicate()
db.close()
adm.execute('drop database bueiro_teste with (force)')
print(f'{sum(ok)}/{len(ok)} casos aprovados')
sys.exit(0 if all(ok) else 1)
