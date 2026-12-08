@echo off
rem Roda todos os testes automatizados. Nao precisa do ESP32 conectado.
rem testar_integracao.py usa o PostgreSQL do Docker (docker compose up -d); sem ele, aparece como IGNORADO.
chcp 65001 >nul
setlocal
cd /d "%~dp0"
set PYTHONUTF8=1
python --version >nul 2>&1 && (set PY=python) || (set PY=py)
%PY% -c "import serial" >nul 2>&1 || %PY% -m pip install --user pyserial
%PY% -c "import psycopg" >nul 2>&1 || %PY% -m pip install --user "psycopg[binary]>=3.2,<4"

echo ===== Servidor (banco em memoria) =====
%PY% testes\testar_servidor.py
echo.
echo ===== Ponte serial =====
%PY% testes\testar_ponte.py
echo.
echo ===== Extras: modo sem Docker, painel offline, formato do firmware =====
%PY% testes\testar_extras.py
echo.
echo ===== Integracao com PostgreSQL =====
%PY% testes\testar_integracao.py
pause
