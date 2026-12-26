# Pulse e Arena · relatório de validação local

## Escopo e critérios

O Claude implementou as páginas e a primeira versão da lógica WebSocket.
O Codex revisou o plano, integrou os componentes, construiu os testes,
reproduziu os defeitos e corrigiu o comportamento. As duas aplicações rodam
no servidor C++ existente. Um serviço separado acrescentaria outra variável
ao medir o custo do Vash.

Exigimos 1.000 casos adversariais parametrizados por aplicação, respostas
corretas para 100 conexões simultâneas por aplicação e liberação de todas as
vagas após o fechamento. A contagem usa identificadores únicos dos testes
em cada compilador. Executar o mesmo caso em GCC, Clang e sanitizadores
conta apenas uma vez.

| Aplicação | Casos com entradas adversariais em memória | Total |
| --- | --- | ---: |
| Pulse | 500 tamanhos fora da faixa, 250 tentativas antes da reposição da cota, 250 origens incompatíveis | 1.000 |
| Arena | 500 eixos inválidos, 250 sequências antigas, 250 buffers de saída insuficientes | 1.000 |

Os casos exercitam seis famílias de condições. Eles verificam também a
recuperação da lógica com entradas válidas. A suíte de integração usa
mensagens válidas pela rede local. Não se extrapola essa cobertura para
2.000 vulnerabilidades distintas ou para ataques externos.

## Resultado do placar

**Atualização.** A rodada `20261226-133644-648b3335` com métricas em RAM
passou nos nove gates. O [diagnóstico](PERF_REVIEW.md) e os resultados
anteriores abaixo registram a variabilidade observada.

A execução local `20261226-131757-fdbf0558`
passou em oito de nove gates. `make score` retornou 1. O baseline ficou
inalterado. Cada compilador passou em 2.016 testes GoogleTest. ASan, UBSan
e TSan terminaram sem achados. Os fuzzers HTTP/1.1 e HTTP/2 completaram
3.455.918 execuções sem crashes. O contêiner respondeu 200 em 0,694 s.

| Protocolo | Req/s | p50 µs | p95 µs | p99 µs | RSS KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| HTTP/1.1 de referência | 67.228 | 337 | 615 | 1.067 | 4.932 |
| HTTP/1.1 atual | 62.564 | 352 | 783 | 1.471 | 5.100 |
| HTTP/2 de referência | 142.850 | 1.010 | 3.648 | 6.707 | 10.116 |
| HTTP/2 atual | 166.760 | 863 | 4.254 | 8.222 | 10.304 |

HTTP/1.1 perdeu 6,94% de vazão e aumentou o p95 em 27,32% e o p99 em
37,86%. HTTP/2 aumentou o p95 em 16,61% e o p99 em 22,59%. O aumento
de vazão de HTTP/2 não compensa essas regressões na catraca.

A rodada curta do placar validou 1.200 ecos com p99 de 3,183 ms e
6.000 respostas do Arena com p99 de 3,332 ms. Não houve conexões
residuais. Os resultados abaixo vêm de uma execução separada.

## Comparação com o commit anterior

Compilamos `082a399` com Clang 18 Release em diretório separado e
executamos `bench.measure.measure` na ordem abaixo. Cada linha contém
a mediana de três amostras por protocolo com a mesma afinidade de CPU.

| Ordem | Versão | H1 req/s | H1 p99 µs | H2 req/s | H2 p99 µs |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | 082a399 | 67.502 | 1.566 | 159.173 | 7.019 |
| 2 | Pulse e Arena | 67.775 | 1.483 | 162.952 | 8.344 |
| 3 | Pulse e Arena | 69.029 | 1.064 | 146.727 | 8.342 |
| 4 | 082a399 | 66.657 | 1.553 | 161.621 | 8.275 |

O controle também excedeu o limite de H1 nas duas rodadas. Em H2, o
p99 da versão nova superou o controle em ambas. Duas rodadas por versão
não isolam a causa. O próximo experimento deve manter o corpo da página
idêntico nas duas versões, medir o tempo de espera por escrita e separar
o custo de envio da variação do escalonador.

## Rodada estendida

Ambiente WSL Linux x86-64, binário Release Clang, uma instância por aplicação,
WebSocket em loopback, 100 clientes simultâneos, compilação de sanitizadores
na mesma máquina. Cada cliente mantém no máximo um pedido em trânsito.
As latências de ida e volta incluem a agenda do cliente Python e a leitura
em lote. O pico de RSS é do processo inteiro.

| Aplicação | Respostas verificadas | Hz por cliente | p50 | p95 | p99 | RSS máximo | Conexões restantes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Pulse | 12.000/12.000 | 4,00 | 0,986 ms | 2,112 ms | 2,980 ms | 7.344 KiB | 0 |
| Arena | 60.000/60.000 | 29,99 | 0,715 ms | 1,253 ms | 1,685 ms | 7.348 KiB | 0 |

Pulse alternou 8, 64, 256, 1.024 e 4.096 bytes por mensagem durante 120
rodadas. O cliente comparou 13.075.200 bytes de eco. Arena verificou
sequências, posições, ocupação, vagas e pontuações em 600 rodadas.
A sala cheia gera 612 bytes por resposta, cerca de 1,84 MB/s de saída
a 30 Hz, antes de considerar WebSocket, TLS e TCP. Dobrar a sala mantendo
a mesma arquitetura aumentaria tanto o número de destinatários quanto o
tamanho de cada resposta. Mantenha o teto de 100 até medir uma alternativa.

O Arena responde a comandos. Não há transmissão periódica independente do
cliente. Se o RTT ultrapassar 33 ms, esperar a resposta pode reduzir a
cadência. As rodadas duraram cerca de 30 e 20 segundos, respectivamente.
Elas não demonstram estabilidade por horas, latência pública ou capacidade
de múltiplas réplicas. Não houve tráfego de teste no Fly.io ou na Vercel.

## Regressões e navegador

- Pulse enviava três mensagens nos 800 ms seguintes à pausa. O teste agora
  observa zero e confirma a retomada com pacotes de 4 KiB.
- Um observador do Arena via zero quando o piloto atingia 256 pontos.
  A simulação determinística confirma 256 para ambos após o ajuste.
- Chrome verificou as larguras de 390 e 1.366 px, o movimento visto pela
  segunda janela e a redução de dois jogadores para um ao fechar uma janela.
  As capturas locais ficam em `build/pulse.png` e `build/arena.png`.

## Reprodução

`make score` gera `score.json`. Em `gates.correctness.labs` ficam as
medições curtas com 12 rodadas do Pulse e 60 do Arena. A corretude bloqueia
resultados incompletos. A catraca de 5% continua aplicada ao HTTP/1.1 e HTTP/2.
As novas séries WebSocket ainda precisam de referência própria.

Para repetir a rodada estendida, use o executável indicado em
`gates.build.artifact.path`. Para o teste complementar de interface, disponibilize
Chrome e playwright-core no ambiente Node e passe a URL local do binário.

```sh
python3 -m bench.labs CAMINHO_DO_BINARIO
node tests/e2e/labs.cjs http://127.0.0.1:8080
```

As páginas não pedem nome, texto livre ou dados de cadastro. Os comandos,
o placar e as medições do navegador são temporários. Isso não cobre
eventuais registros de acesso mantidos por provedores de infraestrutura.
