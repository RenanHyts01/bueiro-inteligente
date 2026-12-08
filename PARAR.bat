@echo off
rem Para o servidor e o banco do Docker. Os dados continuam no volume "dados".
cd /d "%~dp0"
docker compose stop
pause
