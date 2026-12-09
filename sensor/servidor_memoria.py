# Modo de reserva SEM Docker e SEM PostgreSQL: sobe o mesmo servidor.py (mesmas rotas, validação e token), mas
# guarda as leituras na memória do Python (últimas 24 h). Use se o Docker não abrir no dia da apresentação.
# Os dados somem ao fechar o programa. Uso, na pasta ProjetoBueiro:
#   python sensor/servidor_memoria.py      → http://localhost:8080
# Depois, em outro terminal: python gateway/ponte_usb.py
import os, sys, threading, time, types
from collections import deque
from pathlib import Path
from http.server import ThreadingHTTPServer

RAIZ = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(RAIZ / 'sensor'))
try:
    import psycopg  # noqa: F401  (não é usado aqui; só evita exigir a instalação)
except ImportError:
    sys.modules['psycopg'] = types.ModuleType('psycopg')
import servidor  # noqa: E402

JANELA_S = 24 * 3600
linhas = deque()  # (em, sensor, cm, turb, eco, trig, rssi, snr), em ordem de chegada
trava = threading.Lock()


class Resultado:
    def __init__(self, r):
        self.r = r

    def fetchone(self):
        return self.r[0] if self.r else None

    def fetchall(self):
        return self.r


def sql(q, args=()):
    """Atende só as consultas que o servidor.py faz, com o mesmo formato de resposta do PostgreSQL."""
    agora = time.time()
    with trava:
        while linhas and linhas[0][0] < agora - JANELA_S:
            linhas.popleft()
        if q.startswith('insert'):
            for i in range(0, len(args), 7):
                linhas.append((agora,) + tuple(args[i:i + 7]))
            return Resultado([])
        if q.startswith('select count(*)'):  # /banco.json: total, primeira, última
            return Resultado([(len(linhas), linhas[0][0], linhas[-1][0])] if linhas else [(0, None, None)])
        if 'limit 20' in q:  # /banco.json: 20 últimas do sensor, mais nova primeiro
            ult = [(l[0],) + l[2:] for l in reversed(linhas) if l[1] == args[0]][:20]
            return Resultado(ult)
        if 'order by em desc limit 1' in q:  # /estado
            for l in reversed(linhas):
                if l[1] == args[0]:
                    return Resultado([(l[0], l[2], l[3], l[4], l[5])])
            return Resultado([])
        if 'group by 1' in q:  # /historico: média por minuto entre [ini, fim)
            s, ini, fim = args
            somas = {}
            for l in linhas:
                if l[1] == s and l[2] is not None and ini <= l[0] < fim:
                    m = int(l[0] // 60)
                    t, n = somas.get(m, (0.0, 0))
                    somas[m] = (t + l[2], n + 1)
            return Resultado([(m, t / n) for m, (t, n) in somas.items()])
        if q.startswith('select extract(epoch from now() - max(em))'):  # /info
            b1 = [l for l in linhas if l[1] == 0]
            if not b1:
                return Resultado([(None, 0, None, None)])
            ult = b1[-1]
            hora = sum(1 for l in b1 if l[0] > agora - 3600)
            return Resultado([(agora - ult[0], hora, ult[6], ult[7])])
        if q.startswith('create'):
            return Resultado([])
        raise ValueError('consulta não prevista no modo memória: ' + q[:60])


servidor.sql = sql
servidor.ORIGEM = 'modo memória · sem banco, os dados somem ao fechar'

if __name__ == '__main__':
    if not os.environ.get('TOKEN'):
        os.environ['TOKEN'] = next(l.split('=', 1)[1].strip() for l in (RAIZ / '.env').read_text(encoding='utf-8-sig').splitlines()
                                   if l.startswith('TOKEN='))
    porta = int(os.environ.get('PORTA', 8080))
    print(f'Modo memória (sem banco). Abra http://localhost:{porta}', flush=True)
    ThreadingHTTPServer(('', porta), servidor.Handler).serve_forever()
