# Avaliação do gate de desempenho · 26 de dezembro de 2026

O Claude Sonnet revisou o código e os resultados em modo de leitura.
O Codex reproduziu as medições no WSL e comparou as hipóteses. Esta
avaliação preserva o placar oficial, a tolerância e o código do servidor.

## O que o placar mede

O placar `20261226-131757-fdbf0558` falhou por cinco métricas. Em HTTP/1.1
a vazão caiu 6,94% e p95 e p99 subiram 27,32% e 37,86%. Em HTTP/2 p95
e p99 subiram 16,61% e 22,59%. A vazão de HTTP/2 subiu 16,74%. Cada
métrica tem veto independente. Ver [relatório original](LAB_REPORT.md).

O teste faz GET / sem jogadores ou ecos WebSocket ativos. Cada amostra
recebe um processo novo. O código adicional pode afetar o binário, mas
o teste não mede a concorrência entre HTTP e partidas. O comando
`make score` roda o desempenho após o fuzzing. A sequência por si só
não prova interferência térmica.

A referência mistura recordes, conforme a regra do projeto. O p99 de
HTTP/1.1 de 1.067 µs veio de `1c62fc4`, quando a referência de vazão era
47.296 req/s. Em `0a5d7f3`, a referência subiu para 67.228 req/s e o p99
anterior permaneceu. Além disso, [a medição](bench/measure.py) usa medianas
de três amostras por métrica. A [catraca](bench/ratchet.py) não exige
que todos os recordes tenham ocorrido juntos.

## Experimento de afinidade

Mantivemos o servidor na CPU 2 e alternamos a ordem de seis pares por
protocolo. O binário Clang tinha o mesmo SHA-256 do placar. O gerador
usou duas threads em todos os casos. A única alteração planejada foi o
conjunto de CPUs permitido ao gerador. Os valores são medianas das seis
amostras em cada condição.

| Protocolo | CPUs do gerador | Req/s | p50 µs | p95 µs | p99 µs |
| --- | --- | ---: | ---: | ---: | ---: |
| HTTP/1.1 | 4 | 65.219 | 341 | 688 | 1.408 |
| HTTP/1.1 | 4 e 6 | 46.063 | 485 | 809 | 1.177 |
| HTTP/2 | 4 | 152.141 | 799 | 4.422 | 7.768 |
| HTTP/2 | 4 e 6 | 108.324 | 2.047 | 3.551 | 5.043 |

O p99 de HTTP/2 caiu em seis dos seis pares, junto com uma perda de
28,8% na vazão mediana. Liberar outra CPU altera a carga efetiva e o
ritmo das requisições. Não há base para trocar a afinidade só para passar
no p99. É preciso medir também com taxa de chegada controlada.

## Início da carga de HTTP/2

Nas três amostras originais de 60 mil requisições, os horários de início
registrados pelo h2load cobriram de 350 a 380 ms. Recalculamos o p99
ordenando as requisições por início e removendo os primeiros 10% somente
para diagnóstico.

| Amostra | P99 completo, µs | P99 dos 90% finais, µs |
| --- | ---: | ---: |
| 1 | 5.313 | 4.961 |
| 2 | 8.222 | 6.585 |
| 3 | 8.472 | 8.467 |

A mediana foi de 8.222 para 6.585 µs. Essa diferença mudaria a avaliação
do p99 isolado. A terceira amostra ainda excede o limite de 7.042,35 µs.
Os horários não identificam o tempo de handshake TLS separadamente.
Não se pode atribuir toda a diferença ao TLS.

## Comparação com resposta idêntica

Compilamos o código de `082a399` substituindo apenas `src/index.html`
pela página atual na cópia temporária. O binário novo é o mesmo do placar.
Usamos Clang 18 Release, CPUs 2 e 4 e ordem alternada AB/BA por dez pares.
Em cada execução HTTP/1.1 verificamos os bytes da página antes de rodar
wrk durante cinco segundos. HTTP/2 usou 500 mil requisições por amostra,
16 conexões, 16 streams por conexão e TLS. São 10 milhões de respostas
HTTP/2 no total. As medianas abaixo não substituem o perfil oficial.

| Protocolo e métrica | Controle | Atual | Pares em que o atual piorou |
| --- | ---: | ---: | ---: |
| H1 req/s | 66.523 | 67.110 | 5/10 |
| H1 p95 µs | 723,5 | 652 | 4/10 |
| H1 p99 µs | 1.788,5 | 1.410,5 | 4/10 |
| H2 req/s | 172.749 | 171.799 | 7/10 |
| H2 p95 µs | 3.314,5 | 3.720,5 | 8/10 |
| H2 p99 µs | 6.853 | 7.056 | 7/10 |

O p99 do controle em H1 variou de 977 a 2.973 µs. Sete das dez
amostras do controle e nove das dez atuais ficaram acima de 1.120,35 µs.
Essas frequências são de amostras individuais. O gate usa a mediana de três.

Em H2, o p95 merece prioridade. A razão entre as medianas indica aumento
de 12,25%. A média geométrica das razões por par indica aumento de 14,2%.
O teste exploratório bilateral de inversão de sinais sobre log-razões
deu p = 0,076 para p95 e p = 0,398 para p99, sem ajuste para múltiplas
comparações. Com dez pares, possível dependência temporal e várias métricas,
o sinal justifica investigação, sem estabelecer causalidade ou equivalência.

O processo do servidor consumiu medianas de 5,04 e 5,06 segundos de CPU
em H1 e 2,853 e 2,854 segundos em H2, respectivamente. A espera mediana
na fila do escalonador Linux foi inferior a 2 ms por execução nos dois
binários. O dado de /proc não mede toda a espera da máquina virtual no
Windows nem o agendamento do cliente. Não há evidência suficiente para
atribuir a falha ao WSL.

## Decisão na data da análise

Uma execução posterior com a instrumentação de escrita passou nos nove
gates (`20261226-133644-648b3335`). A variabilidade entre rodadas ainda
precisa ser investigada. A decisão abaixo refere-se ao binário analisado.

Manter a aprovação bloqueada e preservar a referência de 5%. A próxima
medição deve fixar a taxa de chegada em níveis abaixo da saturação e
registrar o tempo desde a leitura até a conclusão da escrita TLS por lote,
o número de frames por lote e a espera do gerador. Isso separa picos de
fila no servidor de atrasos observados somente pelo cliente. Repetir em
Linux dedicado antes de propor um novo perfil de medição.

Os dados locais estão em `build/eval_perf.jsonl` e `build/matched.jsonl`.
Os scripts diagnósticos e a revisão do Claude acompanham os dados em
`build/perf-review.zip`. Não houve mudança do servidor ou da catraca.
