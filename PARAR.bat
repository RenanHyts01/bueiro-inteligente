@echo off
rem Para o servidor e o banco do Docker (Docker Desktop ou o Docker do Ubuntu no WSL). Os dados continuam no volume "dados".
cd /d "%~dp0"
docker info >nul 2>&1 && (docker compose stop) || (wsl -d Ubuntu -u root -- bash -lc "cd \"$(wslpath '%CD%')\" && docker compose stop")
pause
