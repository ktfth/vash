# Interferência no Vash

## Atualização do candidato C

O histórico abaixo descreve A e B no commit 8588906. O código desta
revisão com as mesmas duas opções ligadas produz C. O padrão continua
desligado. A mudança é restrita ao build de laboratório.

* H1 no Linux usa [TCP_NOTSENT_LOWAT](https://docs.kernel.org/networking/ip-sysctl.html#tcp-variables)
  para limitar dados ainda não enviados durante respostas grandes. O
  limiar de 32 KiB permite retomar a escrita ao longo da transferência.
  O valor anterior é restaurado para keep-alive. Sem suporte ou em erro
  de configuração, permanece o comportamento de B. O limiar não é um
  teto de memória total do socket.
* H2 mantém prazo de entrada e de inatividade da conexão. A resposta
  sem progresso expira separadamente. Ao receber mais entrada, o servidor
  enfileira RST_STREAM com CANCEL para o stream vencido, conforme
  [RFC 9113 §§6.4 e 7](https://www.rfc-editor.org/rfc/rfc9113.html#section-6.4).
  A liberação continua no callback close do nghttp2. Em silêncio total,
  o prazo de inatividade ainda pode fechar a conexão. O teste stalled_output
  verifica o código de cancelamento e lê outro stream no mesmo socket.

### Como repetir C

Executar em Linux a partir da raiz com os diretórios de saída livres.
O comparador chama o segundo executável de B nos arquivos, mesmo quando
o binário passado é C. O controle A mantém apenas as rotas de medição.

```bash
d=/tmp/vash105-lab
for variant in A C; do
  trial=OFF
  if [ "$variant" = C ]; then trial=ON; fi
  cmake -S . -B "$d/build-$variant" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++-18 -DVASH_INTERFERENCE=ON -DVASH_PROGRESS_TRIAL=$trial
  cmake --build "$d/build-$variant" --parallel 2
  ctest --test-dir "$d/build-$variant" --output-on-failure
  cp "$d/build-$variant/vash" "$d/$variant"
done
python3 -m tests.regressions.stalled_output /tmp/vash105-lab/C
python3 -m tests.regressions.interference /tmp/vash105-lab/C
python3 -m tests.regressions.repeat_interference /tmp/vash105-lab/C h1 build/repeat-c-h1
python3 -m tests.regressions.repeat_interference /tmp/vash105-lab/C download build/repeat-c-h2
python3 -m tests.regressions.repeat_interference /tmp/vash105-lab/C structural build/repeat-c-structural --workers 2
python3 -m bench.interference /tmp/vash105-lab/A /tmp/vash105-lab/C build/slow105-c --quick --steps 500 1000 2000 4000 8000 16000
```

O ensaio local reutilizou A e recompilou C incrementalmente no diretório
B-build. SHA-256 de C registrado nos resumos JSON. As rodadas funcionais
se sobrepuseram, com 10 processos de servidor por protocolo e 100 conexões
por processo. Cada download valida o corpo inteiro de 8 MiB a 64 KiB/s.

| Ensaio C | Sucessos | Curtas válidas | Mediana de duração | p99 de duração |
|---|---:|---:|---:|---:|
| H1 e reutilização do socket após o download | 1000/1000 | 1000 | 128,002 s | 128,065 s |
| H2 multiplexado | 1000/1000 | 33000 | 128,002 s | 128,006 s |
| Regressão estrutural com reinício | 1000/1000 | — | 18,13 ms | 52,88 ms |

Zero recusas e expirações nos dois ensaios de download. C passou CTest,
53 casos E2E e 16 verificações estritas H1. O teste de parada deliberada
observou as duas expirações esperadas e preservou o socket H2. Não houve
repetição dos sanitizadores em C. O p99 da tabela é a duração da rodada
funcional, não a latência dos pedidos pequenos.

### Latência com C em uma rodada curta

Uma fase por célula, em µs. A taxa foi fixada em 70% do maior degrau
estável de cada cenário. Os dados locais estão em build/slow105-c.

| Protocolo | GET/s | n por fase | p99 A controle / misto | p99 C controle / misto | Razão A / C |
|---|---:|---:|---:|---:|---:|
| H1 | 2800 | 14000 | 4575 / 2808 | 5835 / 19492 | 0,61 / 3,34 |
| H2 mesma conexão | 2800 | 14000 | 15929 / 7257 | 9449 / 12666 | 0,46 / 1,34 |
| H2 separadas | 1400 | 7000 | 38408 / 2905 | 4741 / 2362 | 0,08 / 0,50 |

Os pedidos curtos foram válidos. Houve uma expiração por misto em A,
com reconexão no H2 compartilhado. C não expirou nem reconectou no
intervalo de 5 s. O p99 misto subiu em H1 e H2 compartilhado. Em H1
o próprio p99 de atraso de despacho passou de 1393 para 8844 µs entre
os mistos A e C. Não atribuir toda a diferença ao servidor. Não há
par elegível para promoção. O próximo ensaio deve separar a espera
do gerador e o tempo dentro do executor com carga abaixo da saturação
e janelas ativas equivalentes.

## Critério definido antes dos pares

O baseline local tem tolerância 0,05 para outras cargas. Sem SLO para
este ensaio, exigir redução mediana de p99 sob interferência de pelo menos
10%, superior à amplitude relativa da referência, melhora em 4 de 5 pares,
perda de vazão útil até 3%, nenhum erro novo e download completo. Não usar
a alternativa de memória. Um ensaio curto serve só para diagnóstico.
A expiração da referência impede tratar p99 de sobreviventes como ganho.

## Checkout e propriedade

Base local main em 0edc9e0b7fe6ad8ee1407cbdb41e1a0d6740512c. Nenhum
AGENTS.md encontrado. Estado anterior de `git status --short --branch`,
sem alterações de índice, preservado abaixo.

```
## main...origin/main
 M BACKLOG.md
 M DECISIONS.md
 M EXPERIMENTS.md
 M Makefile
 M README.md
 M bench/ratchet.py
 M tests/e2e/http.py
 M tests/e2e/labs.cjs
 M tests/unit/protocol.cpp
 M tests/unit/test_measure.py
 M tests/unit/test_ratchet.py
 M tools/harness.py
 M tools/score.py
?? .github/workflows/distribution.yml
?? Dockerfile.release
?? bench/README.md
?? bench/core_trial.py
?? bench/profile_core.py
?? deploy/oracle/
?? gateway/
?? starter/
?? tests/e2e/standalone.py
?? tests/regressions/gateway_gate.py
?? tests/regressions/gateway_http.py
?? tools/distribute.py
```

[Fluxo de Cowboy e Ranch](https://ninenines.eu/docs/en/cowboy/2.23/guide/flow_diagram/)
separa listener, transporte, protocolo e tratamento da solicitação. No
Vash, conforme ADR 002, 003, 011, 015, 016 e 019, o mesmo executor
executa as etapas. Uma corrotina cede controle em esperas assíncronas.
CPU síncrona, alocações, cópia e handlers podem bloquear todos. Não há
preempção ou supervisão de processos da BEAM.

* `src/listener.cpp`, run mantém io_context, TLS, acceptors e Metrics.
  accept aguarda async_accept, aplica TCP_NODELAY e admissão compartilhada
  de 128, com retry de 100 ms em erro. co_spawn move o socket. Admission
  no callback de conclusão libera a vaga. SIGTERM/SIGINT chamam io.stop,
  sem garantia de drenagem. Destruição do contexto libera tarefas pendentes.
* `src/conn.cpp`, plain_connection detecta PRI. Em `src/tls.cpp`,
  configure_tls e alpn configuram OpenSSL. `src/tls_conn.cpp`,
  tls_connection controla handshake, seleção e async_shutdown.
* HTTP/1.1 implementado em `src/conn_impl.hpp`, http1 e send_h1.
  `src/parser.cpp`, parse_header e origin_target com Beast, depois
  `src/router.cpp`, route e make_h1. Uma escrita por vez mantém a ordem.
  O corpo aponta para armazenamento imutável ou snapshot da resposta.
  `src/project.cpp`, load_project lê os arquivos antes do loop, até
  4 MiB por arquivo. A fixture de 8 MiB só existe no build de teste.
* HTTP/2 implementado via ALPN ou prior knowledge, frames e crédito
  delegados a nghttp2. http2 usa lotes de 8 KiB ou 16 KiB com TLS,
  escreve antes da próxima leitura. `src/h2.cpp`, H2::receive, begin,
  respond, read_body, next_output e close mantêm até 32 entradas em
  streams_ e liberam a resposta no encerramento. H2::deadline calcula
  o mínimo entre o relógio de inatividade e cada expires. O transporte
  Beast aplica esse prazo à conexão. Um único stream pode encerrá-la.
* WebSocket implementado via Beast em websocket e lab_loop, watchdog
  com geração e cancelamento, eco e Arena por solicitação, sem broker.
  HTTP/3 ausente. Gateway opcional não participa do ensaio.

## Hipótese e desenho

[RFC 9112 §§9.3–9.6](https://www.rfc-editor.org/rfc/rfc9112.html#section-9.3)
e [RFC 9113 §§5.2 e 6.9](https://www.rfc-editor.org/rfc/rfc9113.html#section-5.2)
orientam persistência, fechamento e janelas independentes. A política de
tempo é local. A expiração aos três segundos também ocorre com uma
requisição curta por segundo. Na sondagem H2, 196608 bytes em 3,001 s,
uma expiração e perda do socket compartilhado. Em H1 o contador subiu
mesmo com bytes disponíveis no buffer TCP. A leitura do cliente não
comprova que o servidor continua escrevendo.

B testa um só fator, renovação após cruzar cada 32 KiB, meio segundo na
taxa alvo. H1 usa avanço do serializer Beast para respostas grandes.
Em H2 o avanço é do produtor de DATA, limitado pelo crédito, antes da
confirmação da escrita. O prazo de transporte continua protegendo a
escrita. PING, outros streams e mero crédito sem DATA não renovam o
prazo do stream lento. Um stream totalmente parado ainda pode expirar
a conexão. Não alterar admissão ou impor novas filas sem perfil.

O cliente H2 usa SETTINGS_INITIAL_WINDOW_SIZE de 4096 para todos,
suficiente para cada resposta pequena. Só o stream grande espera
reposição a 65536 B/s. A conexão recebe 16 MiB extras e restituição
de cada DATA. O leitor entende somente as respostas das fixtures.
H1 usa oito sockets persistentes mais um com SO_RCVBUF de 16 KiB.
O processo tem uma thread verificada via procfs. Todos os sockets são
locais, TLS desligado. Afinidade nos dois primeiros CPUs permitidos.
Nenhum sorteio de carga. A máscara WS usa aleatoriedade do SO.

Cada fase inicia chegadas no relógio monotônico, até 256 tarefas em
voo. O CSV guarda microssegundos desde o início inclusive para erros.
Percentis por posto mais próximo, somente respostas válidas. TTFB H2
é a leitura dos nove bytes de cabeçalho. A janela ativa usa o instante
previsto dentro do download observado pelo consumidor. No H1 pode
incluir drenagem de TCP após a expiração. CPU em frações de núcleo,
VmHWM em KiB. Invalidar se CPU do gerador ≥85%, oferta <99%, limite
de tarefas, erros, drenagem >3% ou medianas de atraso de despacho
crescentes em todos os quartos. Escada até o primeiro degrau instável.
O teto medido vale para este gerador. Não é capacidade do servidor.

## Reprodução

Na raiz Linux, ou via `wsl -d OpenClawGateway -u root -- runuser -u openclaw -g openclaw -G docker -- bash`
no Windows deste checkout. O diretório de saída de cada execução deve ser novo.
Os builds locais usaram os seguintes comandos em bash, com logs em /tmp.
O primeiro Release e os testes Python precederam as mudanças.

```bash
d=/tmp/vash105-lab; mkdir -p $d; python3 -m unittest discover -s tests/unit >$d/python.log 2>&1 || tail $d/python.log
for mode in release address,undefined thread; do
  b=$d/$mode
  san=$mode
  if [ $mode = release ]; then san=""; fi
  (cmake -S . -B $b -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++-18 -DVASH_SANITIZER=$san &&
   cmake --build $b --parallel 3 &&
   ctest --test-dir $b --output-on-failure) >$d/$mode.log 2>&1 || tail $d/$mode.log
done
b=$d/release
cmake -S . -B $b -DVASH_INTERFERENCE=ON && cmake --build $b --parallel 2 && cp $b/vash $d/A && ctest --test-dir $b
cmake -S . -B $d/B-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++-18 -DVASH_INTERFERENCE=ON -DVASH_PROGRESS_TRIAL=ON && cmake --build $d/B-build --parallel 2 && ctest --test-dir $d/B-build && cp $d/B-build/vash $d/B
for name in A B; do
  python3 -m tests.regressions.interference $d/$name
  python3 -m bench.interference_edges $d/$name $d/edges$name.json
done
python3 - <<'PY'
from tools.harness import Server,make_certificate
from tests.e2e.http import end_to_end,strict_http1
from pathlib import Path
d=Path('/tmp/vash105-lab')
keys=make_certificate(d/'keys')
for name in ['A','B']:
 with Server(d/name,d/('e2e'+name),keys) as s:
  print(name,end_to_end(s))
  r=strict_http1(s)
  assert all(v['actual']==v['expected'] for v in r.values())
  print(len(r))
PY
python3 tools/check_http105.py --received-only
python3 tools/check_http105.py
python3 -m bench.interference $d/A $d/B build/slow105 --quick
python3 -m bench.interference $d/A $d/B build/slow105-full
```

A última linha aquece 30 s por cenário, mede 180 s e alterna cinco
pares AB/BA por protocolo. A opção rápida usa 1 s e 5 s, um par AB.
Cada protocolo gera controles e mistos por versão. `same` usa uma
conexão H2 e `split` duas. Os JSON guardam p50, p95 e p99 nessa ordem.
`pairs.json` guarda razões mesmo quando inválidas para decisão.
O programa de pico herda limite de 256 MiB de espaço virtual por processo
e prazo externo de 10 s. Replica 100 eventos por cliente em três ecos
independentes. A fila é o saldo enviado sem eco observado pelo cliente.

Reverter o experimento com `-DVASH_PROGRESS_TRIAL=OFF`. Para eliminar
também as rotas, reconfigurar com `-DVASH_INTERFERENCE=OFF` e recompilar.
Não usar os binários de laboratório em distribuição.

## Execução local e observações

Windows e WSL2 Linux 6.18.58.1 x86_64, i7-1165G7, 8 CPUs lógicos.
Clang 18.1.3, -O3 -DNDEBUG -std=c++20 -Wall -Wextra -Werror,
Boost 1.83, libnghttp2 1.59.0, OpenSSL 3.0.13, Python 3.12.3.
Os arquivos host.json incluem limites, afinidade e parâmetros.
Os diretórios abaixo seguem a convenção de artefatos locais em build/.
O ensaio curto não substitui o placar de CI.

```bash
d=/tmp/vash105-lab
ctest --test-dir /tmp/vash105-lab/address,undefined --output-on-failure
cmake -S . -B $d/thread -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++-18 -DVASH_SANITIZER=thread && cmake --build $d/thread --target vash_unit --parallel 1 && ctest --test-dir $d/thread --output-on-failure
python3 -m bench.interference $d/A $d/B build/slow105-clean --quick --steps 250 500 1000 2000 4000 8000 16000
for name in B A; do for proto in same h1; do python3 -m bench.interference_progress $d/$name $proto build/slow105-clean/$name-$proto.jsonl & done; done; wait
python3 -m bench.interference $d/A $d/B build/slow105-low --quick --steps 10 20 40 80 160 320 640
python3 -m bench.interference_report build/slow105-low
python3 -m unittest discover -s tests/unit
```

* Release inicial e A e B passaram CTest. A e B passaram
  tests.regressions.interference, 53 casos E2E cada e as 16 verificações
  de strict_http1. Os 8 testes Python iniciais e os 10 finais passaram
  no Linux. Python nativo Windows não importa resource em bench/core_trial.
  O CTest ASan/UBSan passou. Interrompida a compilação do servidor
  instrumentado na unidade TLS após esgotar swap e receber WSAETIMEDOUT.
  O TSan passou no alvo unitário. Os sanitizadores não cobriram
  a variante B nem a integração de rede. Não foi executado make score
  integral, que inclui GCC, fuzz, h2spec, navegador, gateway e placar.
* build/slow105 é inválido para latência por compilação concorrente.
  build/slow105-clean ainda apresentou saturação do gerador e 43 erros
  de conexão na calibração H2 a 250/s. O ensaio seguinte começa em 10/s.
  Na versão final, a regra de crescimento das medianas exige também
  aumento total acima de um período de chegada. A reconexão H2 é
  serializada e também invalida a fase. A calibração sem degrau estável
  registra falha e continua para o próximo protocolo.
* build/slow105/edges{A,B}.json registra 32 fechamentos em 32 tentativas
  adicionais com 128 vagas ocupadas. Recuperação observada em 20 e 28 ms,
  respectivamente. RSS de pico de 6460 e 6920 KiB. Nenhuma das 300
  mensagens por versão se perdeu. Saldos máximos de 2, 2 e 76 em A e
  4, 4 e 77 em B. Ensaio funcional sob carga concorrente. Não inferir
  justiça de broker ou ganho de tempo a partir desses números.
* build/slow105-clean/{A,B}-{same,h1}.jsonl é uma sondagem funcional,
  com quatro processos independentes em paralelo e uma verificação
  curta aproximadamente por segundo. A sondagem para ao observar
  expiração, encerramento ou corpo completo. Não comparar percentis
  nessa sondagem. H2 A fechou com 192512 bytes em 3,016 s. H2 B
  entregou 8388608 bytes íntegros em 128,0004 s a 65535,82 B/s e
  as 123 verificações não registraram expiração. H1 A e B expiraram
  com 307200 e 286720 bytes lidos até a observação. Logo, a renovação
  pelo serializer não basta para H1. O instante da observação inclui
  buffers de TCP e atraso da amostragem.

## P99 e interferência preliminares

A primeira tentativa H2 em build/slow105-low permitiu até 75 tarefas
em voo e resets sob rajada. Descartada por não limitar a concorrência
do cliente aos 32 streams do servidor. O gerador reserva agora uma vaga
para a transferência e inclui espera pelo semáforo na latência total.
Repetição com a compilação TSan suspensa durante o ensaio.

```bash
python3 -m bench.interference $d/A $d/B build/slow105-h2 --quick --protocol split same --steps 20 40 80 160
python3 -m bench.interference_report build/slow105-h2
```

Usar H1 de build/slow105-low e H2 de build/slow105-h2. H1 passou
10, 20 e 40/s, falhou em 80/s por drenagem acima de 3%. H2 passou
20, 40, 80 e 160/s nas duas topologias. É o teto testado nesta
repetição, sem demonstrar saturação. As taxas de 70% foram 28 e 112/s.
Uma observação por célula, p99 em µs. A razão divide misto por controle
da mesma versão. A coluna ativa restringe chegadas à janela observada
pelo consumidor. Vazão na fase mista.

| Caso | Grupo | n por fase | Controle | Misto | Ativa | Razão | Válidas/s |
|---|---|---:|---:|---:|---:|---:|---:|
| H1 | A | 140 | 229810 | 43101 | 43101 | 0,188 | 27,99 |
| H1 | B | 140 | 659119 | 112296 | 112296 | 0,170 | 27,99 |
| H2 mesma | A | 560 | 27947 | 458688 | 467608 | 16,413 | 111,56 |
| H2 mesma | B | 560 | 21814 | 138765 | 129843 | 6,361 | 111,96 |
| H2 separadas | A | 560 | 33146 | 240854 | 258698 | 7,266 | 111,99 |
| H2 separadas | B | 560 | 88289 | 970377 | 970377 | 10,991 | 111,59 |

Nenhum pedido curto inválido nessas fases. A em H2 compartilhado exigiu
uma reconexão. Houve uma expiração por misto de A e em H1 B. O leitor
H2 A perdeu a conexão após 200704 bytes nas duas topologias. B ainda
progredia com 327680 bytes ao corte de 5 s. CPU máxima observada do
gerador nas fases da tabela abaixo de 17% de um núcleo. A dispersão
dos controles e o corte antecipado impedem isolar causa do p99.
Zero pares elegíveis por protocolo. Mediana e faixa dos pares válidos
indefinidas. Nenhuma promoção. O resultado reproduzível é a perda
da conexão compartilhada pelo prazo de um único stream em progresso.

## Limites e sequência

A janela, os resets, a ordem e a reconexão são exercitados na rede.
O teste não força EAGAIN em ponto específico, nem conta cada buffer
liberado ou callback após destruição. Não há prova de ausência de
espera ativa. O gerador mede atraso de despacho, não atraso interno
do loop. Faltam séries de espera no handler e de bytes pendentes
por stream e socket. Não confundir bytes do corpo restante com fila
alocada. A rota grande também paga a primeira alocação no início
do misto. O próximo teste P0 deve correlacionar fila de envio TCP,
avanço do serializer e prazo H1 com SO_SNDBUF controlado, validando
com o mesmo consumidor e um peer completamente parado. Em H2 verificar
cancelamento isolado de stream parado antes de mudar a política de produção.

Sem perfil favorável, manter arenas, cópias, cache, sendfile, retomada
TLS e política do executor atuais. A admissão já é fixa. Não houve
evidência para adaptação. P2 fica isolado em Linux para io_uring,
com Asio atual como fallback. QUIC exige transporte UDP e biblioteca
compatível, com fallback H2 por TCP. Para ambos medir CPU-s/GiB útil,
RSS, erros e p99 com a mesma carga antes de adoção. Não há custo
por GiB estimável desses transportes neste ensaio.

## Repetição funcional de 1.000 casos

No mesmo WSL, com os binários A e B acima, execute a partir da raiz
em diretórios de saída novos. O controle A retorna código 1 ao detectar
as interrupções. Os JSONL e resumos ficam em build/repeat-*.

```bash
d=/tmp/vash105-lab
python3 -m tests.regressions.repeat_interference $d/B structural build/repeat-structural --workers 2
python3 -m tests.regressions.repeat_interference $d/B download build/repeat-h2
python3 -m tests.regressions.repeat_interference $d/A download build/repeat-h2-A
```

Em B passaram 1.000 de 1.000 testes estruturais, cada um com servidor
novo, em 18,77 s no total. O ensaio de download usou dez instâncias
locais por versão com 100 conexões H2 por instância. Cada conexão
requisitou 8 MiB, com crédito de 32 KiB a cada 500 ms e pedidos
de 1 KiB na mesma conexão. O cliente verifica o conteúdo, o tamanho
e END_STREAM sem reconectar. A janela maior que a do benchmark curto
reduz a frequência de reposição e exercita cada renovação de prazo.

| Versão | Downloads completos | Expirações | Recusas | Respostas curtas válidas |
|---|---:|---:|---:|---:|
| A | 0/1000 | 1000 | 0 | 1000 |
| B | 1000/1000 | 0 | 0 | 33000 |

A mediana de bytes recebidos antes da interrupção em A foi 224 KiB.
Em B cada cliente recebeu os 8 MiB e 33 respostas curtas, a última
após END_STREAM. Duração individual mediana de 128,002 s e p99 de
128,028 s para a transferência completa, com taxa mediana de
65535,63 B/s. As execuções se sobrepuseram. São verificações funcionais
concorrentes, sem inferência de p99 dos pedidos curtos ou de progresso
de downloads H1. O candidato continua experimental.
