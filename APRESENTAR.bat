@echo off
rem Bueiro Inteligente - apresentacao com um clique.
rem Sobe o servidor do painel (modo memoria, sem Docker), abre o painel no navegador e liga a ponte USB do ESP32.
rem So mostra o que a placa mede (Bueiros 2 e 3 sem sensor ficam "sem leitura"). Para simular os Bueiros 2 e 3,
rem tire o --sem-simulador da ultima linha de comando.
rem Para encerrar: feche esta janela (servidor e ponte param juntos).
chcp 65001 >nul
setlocal
cd /d "%~dp0"
set PYTHONUTF8=1
title Bueiro Inteligente - apresentacao (feche esta janela para encerrar)

python --version >nul 2>&1 && (set PY=python) || (set PY=py)
%PY% --version >nul 2>&1 || (echo [ERRO] Python nao encontrado. Instale o Python 3 em python.org e marque "Add to PATH". & pause & exit /b 1)
if not exist ".env" (echo [ERRO] Falta o arquivo .env com TOKEN=... na pasta ProjetoBueiro. & pause & exit /b 1)
%PY% -c "import serial" >nul 2>&1 || (
  echo Instalando o pyserial...
  %PY% -m pip install --user pyserial || (echo [ERRO] Nao consegui instalar o pyserial. & pause & exit /b 1)
)

echo [1/3] Iniciando o servidor do painel...
%PY% gateway\esperar_servidor.py http://127.0.0.1:8080/info 1 >nul 2>&1 && (
  echo       Ja havia um servidor rodando na porta 8080: usando ele.
) || (
  rem /b: roda nesta mesma janela, entao fechar a janela encerra o servidor tambem
  start "" /b %PY% sensor\servidor_memoria.py >nul 2>&1
)
%PY% gateway\esperar_servidor.py http://127.0.0.1:8080/info 30 || (echo [ERRO] O servidor nao respondeu. & pause & exit /b 1)

echo [2/3] Abrindo o painel no navegador: http://localhost:8080
start "" http://localhost:8080

echo [3/3] Ponte USB: lendo o ESP32 (a porta e encontrada sozinha; se a placa nao estiver ligada, ela espera).
echo       Nao abra o Serial Monitor da Arduino IDE junto. Para encerrar, feche esta janela.
echo.
%PY% gateway\ponte_usb.py --sem-simulador
pause
