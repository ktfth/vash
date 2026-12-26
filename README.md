# Vash

[Documentação em português](https://vash.aldeia-viva.com.br/) · [Código da página](docs/)

Laboratório HTTP em C++20. O binário `vash` disponibiliza HTTP/1.1,
HTTP/2 com TLS e por prior knowledge, e eco WebSocket em `/ws`.
`/healthz` responde em JSON e `/metrics` usa texto Prometheus.
Abra `/` para acessar a página inicial do Vash. O botão leva a
`/app`, o Órbita, um estúdio de arte generativa com
controles de geometria, paletas e exportação em PNG. A página é
incorporada ao binário durante a compilação.

O mesmo binário serve dois [laboratórios WebSocket](LAB_REPORT.md).
Em `/pulse`, escolha o tamanho do pacote para acompanhar latência, jitter e
perdas. Em `/arena`, abra duas janelas visíveis e mova as naves com as setas,
WASD ou toque. Cada conexão ocupa uma vaga temporária. Fechar ou ocultar
a página encerra a sessão. O servidor não grava partidas nem amostras.

## Verificação

No Ubuntu 24.04 x86-64 ou WSL, com Docker e Buildx acessíveis ao usuário,
execute `bash tools/setup-ubuntu.sh` uma vez para instalar as ferramentas
usadas pelo CI. A verificação completa roda com um comando.

```sh
make score
```

O comando gera `score.json` e retorna 1 se algum gate falhar. Os logs e
artefatos ficam em `build/score/runs/`. No Linux, instale CMake, Make,
GCC, Clang 18 com o runtime, Boost ≥ 1.81, OpenSSL ≥ 3, nghttp2 ≥ 1.59,
GoogleTest, Python 3, curl com suporte a HTTP/2, OpenSSL CLI, h2load,
wrk, Docker com Buildx e h2spec 2.6.0. O workflow de CI instala as
ferramentas no Ubuntu 24.04. Cada execução guarda uma cópia do placar
ao lado dos logs. Os binários de distribuição dependem da glibc do Linux.
O gate de build verifica o vínculo com `ldd` e gera um executável versionado
em `build/release/` com um arquivo SHA-256. Verifique a cópia distribuída
com `sha256sum -c *.sha256` dentro dessa pasta.

Variáveis opcionais incluem `VASH_BUILD_DIR`, `VASH_JOBS`,
`VASH_CLANGXX`, `VASH_GXX`, `VASH_H2SPEC` e `VASH_TOOLCHAIN` (caminho
do toolchain vcpkg). `VASH_FUZZ_MINUTES` define os minutos por alvo,
com padrão de 1. No Windows, `make score WSL="wsl -d NOME"` escolhe
a distribuição no lugar da distribuição padrão. A seleção local pode
ser registrada em `build/local.mk` com `WSL = wsl -d NOME`.

Para compilar pelo manifesto, use um checkout do vcpkg com histórico
que inclua a revisão de `builtin-baseline` e a porta nghttp2 1.64.0.
O build verificado usa o catálogo de 2025.06.13 e o triplet x64-linux.
Além das ferramentas de CI, instale Git, Ninja, zip, unzip, autoconf,
automake e libtool. Após o bootstrap do vcpkg, execute em uma pasta
de build separada das bibliotecas da distribuição.

```sh
cmake -S . -B build/manifest -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/manifest --parallel 2
ctest --test-dir build/manifest --output-on-failure
```

## Execução

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel 2
build/release/vash --port 8080 --tls-port 8443 --cert cert.pem --key key.pem
```

O servidor escuta em loopback por padrão. A configuração aceita
`--bind` e portas efêmeras com valor `0`. Um certificado e sua chave
PEM são obrigatórios ao habilitar a porta TLS. O harness gera sua
própria identidade de teste.

Consulte `http://127.0.0.1:8080/metrics` no mesmo host ou namespace de
rede do processo. Um cliente remoto recebe 404 por padrão. Em rede
protegida, `VASH_PUBLIC_METRICS=1` libera a coleta em todos os listeners
sem autenticação. Se o proxy encaminha por loopback, bloqueie a rota
no proxy. Veja a [revisão de AppSec](APPSEC.md).

### Tempos de escrita em memória

Com o Vash rodando, consulte os tempos de escrita no próprio servidor.

```sh
curl --http1.1 -fsS http://127.0.0.1:8080/metrics | grep '^vash_write'
```

Cada processo mantém em RAM os últimos 256 tempos de escrita por
protocolo. As janelas ocupam 2 KiB no total. Os valores ficam zerados
até a primeira escrita e reiniciam com o processo. Sem tráfego, os
percentis permanecem iguais. Confira se o total avançou entre consultas.

| Série por protocolo | Interpretação |
| --- | --- |
| `vash_writes_total` | Escritas concluídas com sucesso desde a inicialização |
| `vash_write_bytes_total` | Bytes entregues pela operação de escrita, antes da criptografia |
| `vash_writes_ge_1ms_total` | Escritas que levaram pelo menos 1 ms |
| `vash_write_p50_microseconds`, `vash_write_p95_microseconds`, `vash_write_p99_microseconds` | Percentis em microssegundos na janela recente |

Em HTTP/1.1 cada amostra corresponde à escrita de uma resposta, exceto
a própria consulta de métricas. Em HTTP/2 uma amostra representa um lote
de saída, que pode incluir controle ou mais de um stream. Consulte via
HTTP/1.1 para preservar as duas janelas. Os tempos cobrem a chamada
assíncrona até a retomada da corrotina. A latência do cliente inclui
outras etapas. O formato de texto funciona sem coletor, banco ou volume.

## Catraca

Selecione um perfil estável com `VASH_BENCH_PROFILE`. Os relatórios
registram as medições mesmo quando o perfil ainda não tem baseline.
Com os demais gates verdes, revise a coleta e aceite-a com
`python3 -m bench.ratchet --accept-score score.json`. O comando
mantém os melhores valores e exige um commit separado para o baseline.
O perfil de CI também precisa de coleta aprovada no hardware em que
a comparação ocorrerá.

## Extensão da suíte

Acrescente casos HTTP/1.1 nos arquivos `tests/regressions/http1*.json`
com `id`, `request` e `status`. O CMake descobre testes C++ em
`attacks/*.cpp`. O gate de segurança executa a suíte `H2Limits` e
registra o RSS do processo GoogleTest. Os dois testes usam sessões
nghttp2 em memória, com limites reais, sem tráfego externo. O teto de
conexões e a recuperação do serviço são verificados no processo do servidor.
