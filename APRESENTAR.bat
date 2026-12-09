@echo off
rem Bueiro Inteligente - apresentacao com um clique.
rem Sobe o PostgreSQL e o servidor do painel no Docker (Docker Desktop, ou o Docker dentro do Ubuntu do WSL),
rem abre o painel e a tela Banco de dados no navegador e liga a ponte USB do ESP32.
rem Sem Docker, cai sozinho no modo memoria (sem banco; os dados somem ao fechar).
rem So mostra o que a placa mede (Bueiros 2 e 3 sem sensor ficam "sem leitura"). Para simular os Bueiros 2 e 3,
rem tire o --sem-simulador da ultima linha de comando.
rem Para encerrar: feche esta janela. Os dados gravados continuam no banco (volume "dados").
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

echo [1/4] Subindo o banco PostgreSQL e o servidor do painel no Docker...
%PY% gateway\esperar_servidor.py http://127.0.0.1:8080/info 1 >nul 2>&1 || goto subir
echo       Ja havia um servidor rodando na porta 8080: usando ele.
goto servidor_ok
:subir
rem Sem blocos entre parenteses aqui: o ")" dos comandos do bash fecharia o bloco do cmd antes da hora.
set MODO=memoria
docker info >nul 2>&1 || goto tentar_wsl
docker compose up -d --wait && set MODO=docker
goto subiu
:tentar_wsl
wsl -d Ubuntu -u root -- docker --version >nul 2>&1 || goto subiu
rem /b: este wsl fica preso a esta janela e mantem o Ubuntu ligado; fechar a janela desliga o Docker junto
start "" /b wsl -d Ubuntu -u root -- sleep infinity
wsl -d Ubuntu -u root -- bash gateway/docker_wsl.sh && set MODO=docker
:subiu
if "%MODO%"=="docker" (
  echo       Docker no ar: as leituras ficam gravadas no PostgreSQL.
) else (
  echo       [AVISO] Docker indisponivel: usando o MODO MEMORIA, sem banco. Os dados somem ao fechar.
  start "" /b %PY% sensor\servidor_memoria.py >nul 2>&1
)
%PY% gateway\esperar_servidor.py http://127.0.0.1:8080/info 90 || (echo [ERRO] O servidor nao respondeu. & pause & exit /b 1)
:servidor_ok

echo [2/4] Abrindo o painel no navegador: http://127.0.0.1:8080
start "" http://127.0.0.1:8080
echo [3/4] Abrindo a tela Banco de dados: http://127.0.0.1:8080/banco
start "" http://127.0.0.1:8080/banco

echo [4/4] Ponte USB: lendo o ESP32 (a porta e encontrada sozinha; se a placa nao estiver ligada, ela espera).
echo       Nao abra o Serial Monitor da Arduino IDE junto. Para encerrar, feche esta janela.
echo.
%PY% gateway\ponte_usb.py --sem-simulador
pause
