\echo '=== Resumo da tabela leitura no PostgreSQL ==='
select count(*) as linhas_gravadas,
       count(distinct date_trunc('second', em)) as pacotes,
       to_char(min(em) at time zone 'America/Sao_Paulo', 'DD/MM/YYYY HH24:MI:SS') as primeira,
       to_char(max(em) at time zone 'America/Sao_Paulo', 'DD/MM/YYYY HH24:MI:SS') as ultima
from leitura;

\echo '=== Ultimas 15 leituras do Bueiro 1 ==='
select to_char(em at time zone 'America/Sao_Paulo', 'DD/MM/YYYY HH24:MI:SS') as gravado_em,
       sensor + 1 as bueiro, cm as distancia_cm, turb as turbidez_v, eco, trig, rssi, snr
from leitura where sensor = 0
order by em desc limit 15;
