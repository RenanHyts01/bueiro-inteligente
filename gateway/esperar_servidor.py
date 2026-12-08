# Espera o servidor do painel responder (usado pelo INICIAR.bat). Sai com 0 quando responde, 1 após o limite.
# Uso: python gateway/esperar_servidor.py [url] [segundos]
import sys, time, urllib.request

url = sys.argv[1] if len(sys.argv) > 1 else 'http://127.0.0.1:8080/info'
limite = float(sys.argv[2]) if len(sys.argv) > 2 else 90
fim = time.time() + limite
while time.time() < fim:
    try:
        urllib.request.urlopen(url, timeout=2).read()
        print('Servidor no ar:', url.rsplit('/', 1)[0])
        sys.exit(0)
    except OSError:
        time.sleep(1)
print('Servidor não respondeu em', int(limite), 's:', url)
sys.exit(1)
