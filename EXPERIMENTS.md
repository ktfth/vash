# Experimentos

## 2026-12-24 — Arquivo de latência do h2load

A hipótese era que gravar uma linha por resposta no volume Windows
montado no WSL aumentava a latência e reduzia o RPS medido. As duas
rodadas de `make score` usaram o perfil `local-linux`, o mesmo binário e
três amostras de 60.000 requisições HTTP/2. A segunda rodada gravou o
arquivo temporário no sistema de arquivos do Linux.

| Métrica HTTP/2 | Volume Windows | Temporário Linux |
| --- | ---: | ---: |
| RPS | 1.942,18 | 21.458,25 |
| p50 | 65,071 ms | 11,800 ms |
| p95 | 103,941 ms | 14,675 ms |
| p99 | 119,969 ms | 16,224 ms |
| Pico de RSS | 10.708 KiB | 10.372 KiB |

A alteração no harness foi mantida. Os números medem a mudança na
coleta. O perfil continua sem baseline aceito.

Para cada experimento, registre hipótese, comando, perfil, valores
antes e depois e decisão de manter ou reverter.
