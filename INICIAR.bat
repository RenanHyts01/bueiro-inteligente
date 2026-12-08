@echo off
rem Bueiro Inteligente - sobe servidor + banco, abre o painel e liga a ponte USB.
rem Duplo clique neste arquivo. Para parar: feche esta janela e rode PARAR.bat.
chcp 65001 >nul
setlocal
cd /d "%~dp0"
set PYTHONUTF8=1

python --version >nul 2>&1 && (set PY=python) || (set PY=py)
%PY% --version >nul 2>&1 || (echo [ERRO] Python nao encontrado. Instale o Python 3 em python.org e marque "Add to PATH". & pause & exit /b 1)

if not exist ".env" (
  echo [ERRO] Falta o arquivo .env com TOKEN=... na pasta ProjetoBueiro.
  pause & exit /b 1
)

%PY% -c "import serial" >nul 2>&1 || (
  echo Instalando o pyserial...
  %PY% -m pip install --user pyserial || (echo [ERRO] Nao consegui instalar o pyserial. & pause & exit /b 1)
)

set MODO=docker
docker info >nul 2>&1 || set MODO=memoria
if "%MODO%"=="docker" (
  echo [1/3] Subindo PostgreSQL e servidor no Docker...
  docker compose up -d --build || set MODO=memoria
)
if "%MODO%"=="memoria" (
  echo [1/3] Docker indisponivel: usando o MODO MEMORIA, sem banco. Os dados somem ao fechar.
  start "Bueiro - servidor (modo memoria)" cmd /k %PY% sensor\servidor_memoria.py
)

echo [2/3] Esperando o servidor responder em http://localhost:8080 ...
%PY% gateway\esperar_servidor.py || (echo [ERRO] O servidor nao respondeu. Com Docker, veja: docker compose logs servidor & pause & exit /b 1)
start "" http://localhost:8080

echo [3/3] Ponte USB: conecte o ESP32 no cabo USB e feche o Serial Monitor da Arduino IDE.
echo       A ponte acha a porta sozinha. Para escolher a porta: %PY% gateway\ponte_usb.py COM5
%PY% gateway\ponte_usb.py
pause
