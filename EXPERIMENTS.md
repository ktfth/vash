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

## Custo de respostas e multiplexação

Hipótese — compartilhar páginas imutáveis e agrupar as escritas do
nghttp2 reduz alocações e operações de E/S por resposta. Ensaios com
Clang em WSL, perfil `local-linux`, carga `loopback-v1`, CPUs 2 e 4.
As medições usam `bench.measure.measure`, a mesma rotina de `make score`.
Cada linha mostra a mediana de três amostras por protocolo.

| Versão | H1 req/s | H1 p99 µs | H1 RSS KiB | H2 req/s | H2 p99 µs | H2 RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Antes, f7e9b30 | 60.210 | 1.442 | 7.816 | 36.237 | 12.313 | 10.404 |
| Páginas compartilhadas, TLS sob demanda e lotes de 8 KiB | 61.726 | 1.382 | 5.228 | 165.612 | 6.813 | 10.684 |
| Resposta H1 serializada e liberação de buffers TLS | 94.158 | 1.822 | 5.196 | 140.727 | 7.388 | 10.596 |
| Repetição da versão serializada | 88.192 | 2.895 | 5.156 | 128.460 | 8.361 | 10.592 |
| Controle com o binário original | 59.587 | 1.159 | 8.192 | 36.163 | 12.552 | 10.980 |

Decisão — manter os lotes, o compartilhamento dos corpos e o contexto TLS
sob demanda. O cache de bytes serializados piorou o p99 nas duas coletas.
Foi substituído pelo reúso das mensagens imutáveis com o serializador
do Beast. Revertida também a liberação de buffers TLS do segundo ensaio.
A combinação reduziu pouco o RSS de H2 e perdeu vazão frente ao primeiro
ensaio. Os números medem conjuntos de mudanças, sem isolar o custo de cada uma.

## Latência de HTTP/1.1 e verificação de campos

Com os cabeçalhos de segurança, o cache de mensagens Beast e o descarte de
seções sem uso pelo linker, dois placares completos mediram p99 de 1.169 e
1.298 µs. O limite do perfil é 1.120,35 µs. O primeiro teste com uma
passagem pelos campos mediu 1.425 µs, com amostras de 2.372, 1.425 e 959 µs.

Em quatro pares alternando a ordem dos binários, o original entregou
61.014 req/s e p99 de 1.184 µs. A versão com uma passagem entregou
65.151 req/s e p99 de 1.254 µs. Em ambos os casos, o processo do servidor
consumiu aproximadamente 5,08 segundos de CPU por rodada de 5,1 segundos.
O controle também ultrapassou a catraca. A variação impede atribuir uma
melhora de cauda apenas à varredura de campos.

Hipótese — usar uma área de memória da própria requisição para os campos
mais comuns reduz a pressão no alocador. No primeiro ensaio isolado da
versão com 512 bytes reservados, medimos 64.607 req/s em H1 e p99 de
1.073 µs, com amostras de 1.832, 1.073 e 1.034 µs. O H2 atingiu
145.351 req/s e p99 de 7.610 µs. O gate usa a mediana, e a dispersão
continua relevante para decidir quando atualizar o baseline.

No placar integrado, o mesmo código mediu 1.279 µs (899, 1.531 e
1.279 µs) e, na repetição, 1.125 µs (1.125, 973 e 1.259 µs). Os dois
resultados excederam a tolerância. Mantida a área de memória local na
combinação final, com um teste de POST de 64 KiB seguido de GET na
mesma conexão.

## Tabelas de caracteres de URI

Hipótese — duas tabelas constantes podem substituir buscas repetidas nas
listas de caracteres permitidos. O teste cobre os 256 valores de byte no
caminho e na autoridade, além de escapes válidos e inválidos.

Com as tabelas, `make score` mediu 1.950, 1.081 e 1.055 µs para o p99
de H1. A mediana de 1.081 µs ficou dentro dos 5% frente aos 1.067 µs
aceitos. O resultado não demonstra estabilidade entre execuções. Mantida
a mudança, com o acompanhamento do p99 como primeira prioridade.

### Resultado integrado

| Protocolo | Req/s | p50 µs | p95 µs | p99 µs | RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 | 67.228 | 337 | 615 | 1.081 | 4.932 |
| HTTP/2 com TLS | 142.850 | 1.010 | 3.648 | 6.707 | 10.332 |

Os nove gates passaram em `20261225-133952-cd3bfd1b`. A comparação com
o binário original usa a mesma máquina e o mesmo perfil de loopback.
As medições não incluem o caminho público pela Vercel e pelo Fly.io.
Na catraca, o p99 de H1 e o RSS de H2 preservam os melhores valores
anteriores de 1.067 µs e 10.116 KiB.

Para cada experimento, registre hipótese, comando, perfil, valores
antes e depois e decisão de manter ou reverter.

## Laboratórios WebSocket

- A hipótese do Pulse era que pausar a coleta também interromperia o tráfego.
  O monitor do Chrome contou 3 envios em 800 ms após a pausa. Ao fechar a
  sessão e suspender a reconexão automática até a retomada, o total caiu
  para 0. Mantida a mudança com regressão em `tests/e2e/labs.cjs`.
- O teste `Labs.SharedScoreMatchesPersonalScoreBeyond255` simulou capturas com
  relógio controlado. Antes, o observador via 0 para um piloto com 256 pontos.
  Depois, ambos viram 256. Compactar as coordenadas em 24 bits preservou os
  612 bytes do snapshot com 100 jogadores. Mantida a alteração.
- Para testar a hipótese de que uma resposta por comando atende à cadência
  de 30 Hz em loopback, usamos `python3 -m bench.labs CAMINHO_DO_BINARIO`.
  O Arena alcançou 29,98 Hz em 600 rodadas e o Pulse 4 Hz em 120 rodadas.
  Primeira medição dessas rotas, sem referência anterior. Resultados e
  limites em [LAB_REPORT.md](LAB_REPORT.md).
- A repetição com o roteador atualizado manteve 4 Hz no Pulse e atingiu
  29,99 Hz no Arena. Os p99 foram 2,980 e 1,685 ms. O teste de mensagens
  começa depois do upgrade. Ele não isola o efeito do cache das páginas.
- A primeira página com navegação cresceu de 1.585 para 1.872 bytes.
  Compactamos o HTML e o desenho, preservando os três links e a animação.
  O corpo passou a 1.394 bytes. O Chrome conferiu os links e a largura.
  Mantida a redução de transferência. Em duas rodadas com a página menor,
  o p99 de H1 foi 1.191 e 1.422 µs contra 1.714 µs na primeira versão.
  As duas rodadas ainda excederam o limite de 1.120,35 µs.
- O roteador passou a reutilizar as respostas HTTP/1.1 de Pulse e Arena
  e a reconhecer GET / antes das demais rotas. O teste de reúso falhou
  antes e passou depois. Mantido no candidato local para avaliação.
  O p99 de H1 foi de 1.422 para 1.471 µs e o de H2 de 7.210 para
  8.222 µs no placar. Não houve ganho demonstrável de latência.
  O controle alternado em [LAB_REPORT.md](LAB_REPORT.md) também encontrou
  variação no commit anterior. A versão continua bloqueada.

## Tempos de escrita sem persistência

Hipótese. O endpoint local pode apresentar a distribuição de tempo de
escrita sem guardar dados dos clientes nem executar um serviço adicional.
Antes, a consulta só informava contagens gerais. O teste
`Metrics.WriteTimingStartsEmpty` falhou pela ausência das séries.

Depois, consultamos o endpoint antes e depois de 1.000 respostas HTTP/1.1
em dez conexões e de uma requisição HTTP/2 com TLS. GCC e Clang registraram
1.000 escritas de HTTP/1.1, 1.613.000 bytes e três lotes de HTTP/2.
Duas coletas consecutivas via HTTP/1.1 preservaram todas as séries de
escrita. Uma nova instância começou com os valores zerados. A verificação
de esquema e atividade entrou no gate de observabilidade do `make score`.

Decisão. Manter a janela fixa de 256 amostras por protocolo e o cálculo
sob demanda. O ensaio funcional ocorreu durante outras compilações e não
estima o custo de CPU da instrumentação.

A execução `20261226-133644-648b3335` passou nos nove gates, com 20
séries de métricas e 2.018 testes por compilador. H1 mediu 66.402 req/s
e p50/p95/p99 de 334/632/1.110 µs. H2 mediu 138.990 req/s e
949/3.533/6.604 µs. Os quatro recordes de latência seguem para a catraca.
Uma rodada verde não permite atribuir a melhora à instrumentação.
