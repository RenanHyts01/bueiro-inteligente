# Ponte USB: no lugar do Wi-Fi do V4, lê a serial do gateway ligado no computador e repassa cada pacote ao servidor.
# O gateway imprime "BI,...,<rssi>,<snr> | HTTP -1": o que vem antes do " | " é exatamente o corpo do POST.
# Uso, com o docker compose rodando: python3 gateway/ponte_usb.py [porta]   (padrão: o primeiro /dev/cu.usbmodem*)
# Não abra o Serial Monitor junto: só um programa lê a porta por vez.
import glob, os, sys, termios, time, urllib.request
from pathlib import Path

TOKEN = next(l.split('=', 1)[1].strip() for l in (Path(__file__).resolve().parent.parent / '.env').read_text().splitlines()
             if l.startswith('TOKEN='))
URL = 'http://localhost:8080/leituras'


def abrir():  # espera o V4 aparecer (desconectado ou reiniciando: a porta some por uns segundos)
    while True:
        portas = sys.argv[1:] or sorted(glob.glob('/dev/cu.usbmodem*'))
        try:
            fd = os.open(portas[0], os.O_RDONLY | os.O_NOCTTY)
            a = termios.tcgetattr(fd)
            a[4] = a[5] = termios.B115200
            a[3] &= ~(termios.ICANON | termios.ECHO)
            a[6][termios.VMIN], a[6][termios.VTIME] = 1, 0
            termios.tcsetattr(fd, termios.TCSANOW, a)
            print('Lendo', portas[0], flush=True)
            return fd
        except (IndexError, OSError):
            time.sleep(1)


fd, buf = abrir(), b''
while True:
    try:
        bloco = os.read(fd, 4096)
    except OSError:
        bloco = b''
    if not bloco:  # V4 desconectou
        os.close(fd)
        fd, buf = abrir(), b''
        continue
    *linhas, buf = (buf + bloco).split(b'\n')
    for linha in linhas:
        linha = linha.decode(errors='replace').strip()
        if not linha.startswith('BI,'):
            continue  # boot, Wi-Fi, pacote com erro de CRC
        corpo = linha.split(' | ')[0]
        try:
            urllib.request.urlopen(urllib.request.Request(URL, corpo.encode(), {'Content-Type': 'text/plain', 'X-Token': TOKEN}), timeout=2)
            print(corpo, flush=True)
        except OSError as e:  # servidor fora ou recusou: perde esse pacote e segue com o próximo
            print(corpo, '→', e, flush=True)
