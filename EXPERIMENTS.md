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
coleta.

## 2026-12-24 — Compatibilidade do manifesto

Com Boost 1.88 e OpenSSL 3.5.0 do vcpkg, a hipótese era que a implementação
de prioridades da RFC 7540 afetava os casos obrigatórios do h2spec.
O nghttp2 1.65 registrou 9 erros em 146 casos. Com 1.64, os 146 passaram.
As duas versões passaram nos testes de limites em memória. Mantida a
versão 1.64 no manifesto do laboratório.

## 2026-12-24 — Escalonamento em loopback no WSL

Na primeira repetição da referência local, o mesmo binário excedeu a
tolerância nos percentis 95 e 99 dos dois protocolos. A hipótese era
que migração entre CPUs e concorrência entre as threads dos clientes
afetavam a medição. Com `make score`, o processo do servidor ficou no
CPU 2 e o cliente no CPU 4. Cada linha resume três amostras por protocolo.

| Rodada | RPS h1 | p99 h1 (µs) | RPS h2 | p99 h2 (µs) |
| --- | ---: | ---: | ---: | ---: |
| Referência inicial | 47.296 | 1.067 | 22.702 | 15.019 |
| Repetição sem afinidade | 47.109 | 1.195 | 21.731 | 16.182 |
| Com afinidade | 65.717 | 974 | 43.610 | 11.660 |

Mantida a afinidade para o benchmark. A melhora observada pertence à
configuração da carga. A referência inicial permanece como base de
comparação até a aceitação de uma nova coleta.

## 2026-12-24 — Aplicação incorporada

O teste da rota `/app` reproduziu o 404 inicial e passou com a página
incorporada. O Chrome recebeu HTTP 200, gerou o PNG e executou os
controles sem erros JavaScript em uma sessão com larguras de 1440
e 390 px. Mantida a página na rota dedicada.

A página inicial passou de 5 bytes para 1.585 bytes. O teste de
pipeline verifica o tamanho informado por HEAD contra o HTML de GET.
O Chrome abriu a página pelo HTTPS da tailnet e navegou até o Órbita.
Os benchmarks continuam usando a raiz, agora com a resposta HTML.

## Documentação em página estática

A hipótese era permitir a consulta do manual sem abrir uma porta do
servidor do laboratório. Antes, o domínio respondia 404. No protótipo
local, `node tests/e2e/docs.cjs http://127.0.0.1:18772/` verificou 36
destinos internos e cinco larguras de tela no Chrome. O teste detectou
um erro de sintaxe no realce de código que impedia abrir o menu.
Após a correção, menu, busca e cópia passaram. Mantida a publicação
independente do binário.

Nas duas execuções de `make score` em WSL, o p95 HTTP/1.1 foi de 1029 e
1158 µs e o p99 de 6421 e 3358 µs. Ambos ultrapassaram a tolerância
em relação a 734 e 1067 µs. O baseline permanece inalterado.

Para cada experimento, registre hipótese, comando, perfil, valores
antes e depois e decisão de manter ou reverter.
