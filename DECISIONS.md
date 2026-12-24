# Decisões

## ADR 001 — Escopo e dependências

C++20, Boost.Asio e Beast, OpenSSL, nghttp2 e GoogleTest. CMake aceita
bibliotecas Linux ou o manifesto vcpkg com `VASH_TOOLCHAIN`. O binário
`vash` agrupa os quatro caminhos de transporte e liga as bibliotecas
da aplicação estaticamente. O sistema fornece a glibc. A imagem
executa o binário como UID 65532. TLS
usa PEM fornecido na inicialização. A porta HTTP fica em loopback por padrão.

Python 3 (stdlib), GNU Make, ldd, curl, CLI OpenSSL, h2spec, Docker/Buildx e
GitHub Actions são dependências dos gates. Python mede RSS via procfs.
Go é dispensado pelo binário versionado de h2spec. O script Lua executa no
wrk fornecido pela distribuição. A imagem de execução usa Ubuntu 24.04.

## ADR 002 — Limites de sessão

Um executor executa o listener e as corrotinas. O estado e os contadores
pertencem ao executor. A admissão é compartilhada por HTTP e HTTPS,
com teto de 128 conexões. Leituras de cabeçalho, corpo, handshake TLS
e mensagens WebSocket têm prazos de 3 s. Escritas têm prazo de 3 s.
Cabeçalhos, URI e corpo são limitados a 16 KiB, 2 KiB e 64 KiB.
O corpo HTTP é consumido em fragmentos de tamanho fixo.

HTTP/1.1 emite uma resposta e encerra a conexão para framing ambíguo.
Beast interpreta o corpo após a validação dos campos. WebSocket
usa o upgrade HTTP/1.1 em `/ws`, sem compressão, com limite de 64 KiB
por mensagem. HTTP/2 usa ALPN `h2` ou prior knowledge na porta HTTP.

## ADR 003 — HTTP/2

nghttp2 mantém framing, HPACK e controle de fluxo. O servidor limita a
32 streams concorrentes, orçamento de cabeçalho por stream, 32 ACKs
pendentes, 32 entradas por SETTINGS e oito CONTINUATIONs por bloco.
O limitador de resets recebe um burst de 32 e reposição de oito por
segundo. A sessão usa prazos por stream e um prazo de atividade.
Uma tabela de 64 intervalos guarda lacunas entre IDs de streams
abertos. Um novo intervalo acima do teto encerra a sessão com GOAWAY
para que o cliente possa reconectar.

O h2spec 2.6.0 cobre RFC 7540 e HPACK via TLS. A seleção por ALPN
torna determinístico o protocolo até quando o prefácio está incorreto.
O CLI curl cobre HTTP/2 limpo com prior knowledge.
[nghttp2](https://nghttp2.org/documentation/nghttp2.h.html) ·
[h2spec](https://github.com/summerwind/h2spec) ·
[RFC 9113](https://www.rfc-editor.org/rfc/rfc9113.html)

## ADR 004 — Placar e catraca

`make score` escreve `score.json` mesmo quando algum gate falha.
Um caso novo HTTP/1.1 entra via `tests/regressions/http1*.json`.
O harness executa os gates independentes depois de uma falha e
preserva os logs por execução. Um gate sem evidência permanece vermelho.

As medianas de três execuções de wrk e h2load são comparadas por perfil
e hardware. O h2load escreve seus dados de latência no temporário
Linux durante a medição. RPS sobe e latência e RSS descem. A tolerância de 5%
é aplicada separadamente a cada métrica. A aceitação do baseline é
explícita e deve entrar em commit próprio.
