@echo off
rem Mostra as leituras chegando no PostgreSQL do Docker, atualizando a cada 2 s. Ctrl+C para sair.
chcp 65001 >nul
setlocal
cd /d "%~dp0"
wsl -d Ubuntu -u root -- bash -lc "cd \"$(wslpath '%CD%')\" && (docker info >/dev/null 2>&1 || service docker start >/dev/null) && docker compose up -d --wait >/dev/null 2>&1; docker compose exec -T db psql -U bueiro -d bueiro < testes/ao_vivo.sql"
pause
