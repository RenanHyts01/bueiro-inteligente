# Uso: python testes/testar_ponte.py   (requer pip install pyserial)
"""Teste de ponta a ponta: placa falsa (socket) → ponte_usb.py → servidor.py real com banco em memória."""
import os, socket, subprocess, sys, threading, time, types
from http.server import ThreadingHTTPServer

PROJ = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path[:0] = [os.path.join(PROJ, 'sensor'), os.path.join(PROJ, 'gateway')]
sys.modules['psycopg'] = types.ModuleType('psycopg')
token = next(l.split('=', 1)[1].strip() for l in open(os.path.join(PROJ, '.env')) if l.startswith('TOKEN='))
os.environ['TOKEN'] = token
import servidor
from ponte_usb import tratar

ok = []
def caso(nome, cond, det=''):
    ok.append(cond); print(('OK  ' if cond else 'FALHOU ') + nome, '|', det)

# 1) função tratar
caso('linha de boot é ignorada', tratar('ets Jun  8 2016 rst:0x1') is None)
caso('erro do rádio é ignorado', tratar('LoRa falhou (código -2)') is None)
c = tratar('BI,12.5,,,1.62,011,111', simular=False)
caso('nó direto ganha RSSI e SNR zerados', c == 'BI,12.5,,,1.62,011,111,0,0', c)
c = tratar('BI,10.0,,,1.70,011,111,-80,9.5 | HTTP 204', simular=False)
caso('linha do gateway mantém RSSI e SNR', c == 'BI,10.0,,,1.70,011,111,-80,9.5', c)
c = tratar('BI,12.5,,,1.62,011,111', agora=1_800_000_000)
p = c.split(',')
caso('simulador preenche Bueiros 2 e 3 e preserva o 1', p[1] == '12.5' and p[4] == '1.62' and p[5] == '000' and p[6] == '111', c)
caso('pacote simulado passa na validação do servidor', len(servidor.ler_pacote(c)) == 3)
caso('pacote PI do nó passa na validação', servidor.ler_pinos(tratar('PI,36=1620,32=3300S,22=B'))[1:] == (0, 0.0))

# 2) ponta a ponta
linhas = []
class Cur:
    def __init__(s, r): s.r = r
    def fetchone(s): return s.r[0] if s.r else None
    def fetchall(s): return s.r
def sql(q, a=()):
    if q.startswith('insert'):
        for i in range(0, len(a), 7):
            linhas.append(tuple(a[i:i + 7]))
    return Cur([])
servidor.sql = sql
srv = ThreadingHTTPServer(('127.0.0.1', 8093), servidor.Handler)
threading.Thread(target=srv.serve_forever, daemon=True).start()

placa = socket.socket(); placa.bind(('127.0.0.1', 0)); placa.listen(1)
porta = placa.getsockname()[1]
ENVIO = [b'rst:0x1 (POWERON_RESET)\r\n', b'BI,12.5,,,1.62,011,111\r\n', b'PI,36=1620,32=3300S,22=B\r\n',
         b'LoRa falhou (codigo -2)\r\n', b'BI,12.7,,,1.61,011,111\r\n', b'BI,,,,1.60,111,111\r\n']
def alimentar():
    con, _ = placa.accept()
    for l in ENVIO:
        con.sendall(l); time.sleep(0.3)
    time.sleep(2); con.close()
threading.Thread(target=alimentar, daemon=True).start()

env = dict(os.environ, PYTHONUTF8='1')
proc = subprocess.Popen([sys.executable, os.path.join(PROJ, 'gateway', 'ponte_usb.py'), f'socket://127.0.0.1:{porta}',
                         '--url', 'http://127.0.0.1:8093/leituras'], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
time.sleep(4)
proc.kill()
saida = proc.communicate()[0]
print(saida.strip())
caso('3 pacotes BI chegaram ao servidor (9 linhas gravadas)', len(linhas) == 9, f'{len(linhas)} linhas')
b1 = [l for l in linhas if l[0] == 0]
caso('Bueiro 1 gravado com a leitura real', [l[1] for l in b1][:2] == [12.5, 12.7] and b1[0][2] == 1.62, str(b1))
caso('leitura sem eco do Bueiro 1 gravada como nula', b1[2][1] is None)
caso('Bueiros 2 e 3 gravados com valores simulados', sum(1 for l in linhas if l[0] > 0 and l[1] is not None) >= 4)
caso('pacote PI chegou ao servidor', servidor.pinos is not None and 36 in servidor.pinos['pinos'])
srv.shutdown()
print(f'{sum(ok)}/{len(ok)} casos aprovados')
