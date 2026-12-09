# Sobe o PostgreSQL e o servidor do painel no Docker do Ubuntu (WSL). Chamado pelo APRESENTAR.bat, na pasta ProjetoBueiro:
#   wsl -d Ubuntu -u root -- bash gateway/docker_wsl.sh
# Fica num arquivo próprio porque o cmd do Windows estraga os ( ) e >/dev/null de um bash -c escrito dentro do .bat.
docker info >/dev/null 2>&1 || service docker start >/dev/null 2>&1
for i in $(seq 30); do docker info >/dev/null 2>&1 && break; sleep 1; done
docker compose up -d --wait
