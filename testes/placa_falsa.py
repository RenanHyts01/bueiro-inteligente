# Imita a saída serial do no_sensor.ino (mesmas regras de formatação) para testar a ponte sem o ESP32.
# Usado por testar_integracao.py e testar_extras.py.
import random

VARRE = [36, 37, 38, 39, 34, 32, 33, 25, 12, 13, 2, 0, 22, 23, 17]  # igual ao no_sensor.ino
COM_ADC = {0, 2, 4, 12, 13, 14, 15, 25, 26, 27, 32, 33, 34, 35, 36, 37, 38, 39}  # digitalPinToAnalogChannel >= 0


def linha_boot():
    return ['ets Jun  8 2016 00:22:57', '', 'rst:0x1 (POWERON_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)',
            'Bueiro Inteligente: no_sensor iniciado']


def linha_bi(cm0, turb_v, eco='011', trig='111'):
    """Como o firmware: cm com 1 casa (vazio sem eco), canais 2 e 3 vazios, turbidez com 2 casas."""
    c = '' if cm0 is None else f'{cm0:.1f}'
    return f'BI,{c},,,{turb_v:.2f},{eco},{trig}'


def linha_pi(pior_caso=False):
    """Varredura de pinos: mV nos pinos com ADC; estado A/B/S nos pinos < 34."""
    p = 'PI'
    for pino in VARRE:
        p += f',{pino}='
        if pino in COM_ADC:
            p += str(3300 if pior_caso else random.randint(0, 3300))
        if pino < 34:
            p += random.choice('ASB')
    return p
