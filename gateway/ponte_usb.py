# Ponte USB: lê a serial da placa ligada no computador e repassa cada pacote ao servidor (POST /leituras).
# Funciona com as duas placas:
#   - nó direto no USB (no_sensor.ino com USAR_LORA = false): imprime "BI,..." e "PI,..." sem os campos do rádio;
#     a ponte completa RSSI e SNR com 0, que o servidor exige no fim do pacote;
#   - gateway LoRa (gateway.ino): imprime "BI,...,<rssi>,<snr> | HTTP -1"; vale o que vem antes do " | ".
# Bueiros 2 e 3 não têm sensor no protótipo: a ponte preenche a distância deles com a água simulada do
# sensor/preview.py (a mesma da prévia do painel). --sem-simulador manda só o que a placa mediu.
# Uso, com o servidor rodando (docker compose up -d):
#   python gateway/ponte_usb.py            → primeira porta USB que achar (COM3 no Windows, /dev/cu.usbmodem… no Mac)
#   python gateway/ponte_usb.py COM5       → porta escolhida
# Requer pyserial: pip install pyserial. Não abra o Serial Monitor junto: só um programa lê a porta por vez.
import argparse, random, sys, time, urllib.request
from pathlib import Path

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    serial = None

RAIZ = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(RAIZ / 'sensor'))
from preview import distancia  # noqa: E402

# 127.0.0.1, não localhost: no Windows "localhost" tenta antes o IPv6 (::1), onde o servidor não escuta, e cada
# POST perde ~2 s. Com 2 pacotes por segundo a fila cresce sem parar e o painel fica cada vez mais atrasado.
URL = 'http://127.0.0.1:8080/leituras'
SIMULADOS = (1, 2)  # canais dos Bueiros 2 e 3
PERDA = 0.03        # fração de leituras simuladas sem eco, como num sensor real


def ler_token():
    return next(l.split('=', 1)[1].strip() for l in (RAIZ / '.env').read_text(encoding='utf-8-sig').splitlines() if l.startswith('TOKEN='))


def tratar(linha, simular=True, agora=None):
    """Linha lida da serial → corpo do POST, ou None se não for pacote (boot, mensagem de erro, CRC ruim)."""
    linha = linha.strip()
    if not linha.startswith(('BI,', 'PI,')):
        return None
    corpo = linha.split(' | ')[0] if ' | ' in linha else linha + ',0,0'  # sem " | " = nó direto, sem rádio
    p = corpo.split(',')
    if simular and p[0] == 'BI' and len(p) == 9:
        t = time.time() if agora is None else agora
        eco, trig = list(p[5]), list(p[6])
        for i in SIMULADOS:
            p[1 + i] = '' if random.random() < PERDA else f'{distancia(i, t):.1f}'
            eco[i], trig[i] = '0', '1'  # como um sensor ligado e respondendo
        p[5], p[6] = ''.join(eco), ''.join(trig)
        corpo = ','.join(p)
    return corpo


def portas_usb():
    return [p.device for p in list_ports.comports() if p.vid is not None]


def abrir(pedida):
    """Espera a placa aparecer (desconectada ou reiniciando, a porta some por uns segundos)."""
    avisou = False
    while True:
        porta = pedida or next(iter(portas_usb()), None)
        if porta:
            try:
                s = serial.serial_for_url(porta, 115200, timeout=2)  # aceita também socket://… nos testes
                print('Lendo', porta, flush=True)
                return s
            except serial.SerialException as e:
                if not avisou:
                    print('Não abriu', porta, '→', e, flush=True)
        elif not avisou:
            print('Nenhuma placa USB encontrada; esperando…', flush=True)
        avisou = True
        time.sleep(1)


def main():
    a = argparse.ArgumentParser(description='Repassa os pacotes da serial USB ao servidor do painel.')
    a.add_argument('porta', nargs='?', help='COM3, /dev/cu.usbmodem…; sem ela, a primeira porta USB')
    a.add_argument('--sem-simulador', action='store_true', help='não preenche os Bueiros 2 e 3')
    a.add_argument('--url', default=URL)
    args = a.parse_args()
    if serial is None:
        sys.exit('Falta o pyserial: pip install pyserial')
    token = ler_token()
    s = abrir(args.porta)
    while True:
        try:
            bruta = s.readline()
        except serial.SerialException:  # cabo puxado
            s.close()
            s = abrir(args.porta)
            continue
        corpo = tratar(bruta.decode(errors='replace'), not args.sem_simulador)
        if corpo is None:
            continue
        try:
            urllib.request.urlopen(urllib.request.Request(args.url, corpo.encode(),
                                                          {'Content-Type': 'text/plain', 'X-Token': token}), timeout=2)
            print(corpo, flush=True)
        except OSError as e:  # servidor fora ou recusou: perde esse pacote e segue com o próximo
            print(corpo, '→', e, flush=True)


if __name__ == '__main__':
    main()
