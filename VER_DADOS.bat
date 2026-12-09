@echo off
rem Mostra o que esta gravado no PostgreSQL do Docker (tabela leitura).
rem O Docker roda dentro do Ubuntu do WSL; os containers precisam estar no ar (docker compose up -d).
chcp 65001 >nul
setlocal
cd /d "%~dp0"
wsl -d Ubuntu -u root -- bash -lc "cd \"$(wslpath '%CD%')\" && (docker info >/dev/null 2>&1 || service docker start >/dev/null) && docker compose up -d --wait >/dev/null 2>&1; docker compose ps --format 'table {{.Name}}\t{{.Image}}\t{{.Status}}' && docker compose exec -T db psql -U bueiro -d bueiro < testes/ver_dados.sql"
pause
