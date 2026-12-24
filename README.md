# Vash

Laboratório HTTP em C++20. O binário `vash` disponibiliza HTTP/1.1,
HTTP/2 com TLS e por prior knowledge, e eco WebSocket em `/ws`.
`/healthz` responde em JSON e `/metrics` usa texto Prometheus.

## Verificação

Execute em Linux ou no WSL.

```sh
make score
```

O comando gera `score.json` e retorna 1 se algum gate falhar. Os logs e
artefatos ficam em `build/score/runs/`. No Linux, instale CMake, Make,
GCC, Clang 18 com o runtime, Boost ≥ 1.81, OpenSSL ≥ 3, nghttp2 ≥ 1.59,
GoogleTest, Python 3, curl com suporte a HTTP/2, OpenSSL CLI, h2load,
wrk, Docker com Buildx e h2spec 2.6.0. O workflow de CI instala as
ferramentas no Ubuntu 24.04.

Variáveis opcionais incluem `VASH_BUILD_DIR`, `VASH_JOBS`,
`VASH_CLANGXX`, `VASH_GXX`, `VASH_H2SPEC` e `VASH_TOOLCHAIN` (caminho
do toolchain vcpkg). `VASH_FUZZ_MINUTES` define os minutos por alvo,
com padrão de 1. No Windows, `make score WSL="wsl -d NOME"` escolhe
a distribuição no lugar da distribuição padrão.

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

## Catraca

Selecione um perfil estável com `VASH_BENCH_PROFILE`. Os relatórios
registram as medições mesmo quando o perfil ainda não tem baseline.
Com os demais gates verdes, revise a coleta e aceite-a com
`python3 -m bench.ratchet --accept-score score.json`. O comando
mantém os melhores valores e exige um commit separado para o baseline.
O perfil de CI também precisa de coleta aprovada no hardware em que
a comparação ocorrerá.

Os limites de reset e de CONTINUATION estão habilitados em nghttp2.
O gate de segurança marca ambos como sem evidência adversarial.
Enquanto essas verificações estiverem pendentes, o placar completo
permanece vermelho.
