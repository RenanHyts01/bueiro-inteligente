\pset footer off
\pset title 'Bueiro 1 - ultimas 10 leituras gravadas no PostgreSQL (atualiza a cada 2 s, Ctrl+C para sair)'
select (select count(*) from leitura) as total_linhas,
       to_char(em at time zone 'America/Sao_Paulo', 'DD/MM/YYYY HH24:MI:SS') as gravado_em,
       cm as distancia_cm, turb as turbidez_v, eco, trig
from leitura where sensor = 0
order by em desc limit 10
\watch 2
