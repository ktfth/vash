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

## ADR 005 — Evidência dos limites de HTTP/2

A suíte `H2Limits` usa a mesma biblioteca `vash_protocol` ligada ao
executável. Verifica o GOAWAY na primeira rejeição por excesso de resets
e o descarte do bloco acima do limite de CONTINUATION. O teste confere
também que o limite exato é aceito. O gate valida o XML do GoogleTest
e o pico de RSS do processo sob o teto de 96 MiB. Essa evidência cobre
o parser em memória. As medições com sockets ficam na suíte de admissão.

## ADR 006 — Pacote Linux

O manifesto fixa a revisão do catálogo vcpkg. O placar lê a versão
do manifesto e publica o binário Clang com SHA-256. O Linux fornece
glibc e o carregador ELF. A configuração Windows local do WSL fica
fora do Git. O provisionamento Ubuntu usa Bash, sudo, tar e coreutils.

## ADR 007 — Compatibilidade com o h2spec

O manifesto escolhe nghttp2 1.64.0 para o laboratório de RFC 7540.
O nghttp2 1.65 removeu as prioridades dessa RFC. A suíte integral
continua obrigatória ao atualizar o catálogo.
[Notas do nghttp2 1.65](https://nghttp2.org/blog/2025/03/02/nghttp2-v1-65-0/)

## ADR 008 — Afinidade no benchmark

O harness seleciona dois núcleos distintos na topologia exposta pelo
Linux, um para o servidor e outro compartilhado pelas duas threads
do cliente. O placar registra os CPUs lógicos selecionados. Com um único
núcleo disponível, os processos herdam a afinidade do executor.
A carga, os percentis e a tolerância continuam definidos por protocolo.

## ADR 009 — Aplicação de demonstração

O CMake incorpora `src/app.html` como texto UTF-8. A rota `/app`
serve HTML, CSS e JavaScript em uma resposta. O navegador desenha
as curvas com Canvas 2D e exporta o PNG localmente. Para validar
a interface e capturar a tela, usamos Chrome e Playwright Core 1.51.1
em uma pasta de build isolada.

A página inicial usa `GET /` e `HEAD /`. O alias `/inicio` permite
que o Tailscale Serve encaminhe a raiz para essa página e `/app`
para o estúdio sem compartilhar a rota de métricas. O proxy é uma
configuração opcional do host.

## ADR 010 — Documentação pública

O projeto `vash-docs` na Vercel recebe apenas o HTML, o CSS e o JavaScript
de `docs/`. Os exemplos usam uma instância local do Vash. O domínio
`vash.aldeia-viva.com.br` serve a documentação sem expor o processo
do laboratório, suas métricas ou certificados.

Para validar uma publicação com Chrome e Node.js, execute na raiz do projeto

```sh
npm install --prefix build/browser playwright-core@1.51.1
NODE_PATH="$PWD/build/browser/node_modules" node tests/e2e/docs.cjs
```

O teste também aceita uma URL local como primeiro argumento.

## ADR 011 — Respostas e memória por conexão

O corpo de uma resposta aponta para conteúdo imutável do binário ou
para uma cópia das métricas mantida pela própria resposta. Cada stream
HTTP/2 conserva essa cópia até o fim do envio. No HTTP/1.1, o Beast
reutiliza três mensagens imutáveis para GET persistente. HEAD, fechamento
e respostas dinâmicas têm mensagens próprias.

Após consumir a entrada, o HTTP/2 reutiliza o mesmo buffer de 8 KiB
para agrupar frames. Um frame maior segue diretamente para a escrita.
A chamada seguinte de nghttp2 só ocorre quando os bytes anteriores já
foram copiados ou transmitidos. A sessão mantém o prazo de escrita
original para o lote inteiro.

O contexto TLS só é criado quando há listener TLS. O linker descarta
seções não referenciadas no binário Linux de distribuição.

## ADR 012 — Acesso às métricas e páginas públicas

O endereço TCP do par determina o acesso às métricas uma vez por
conexão. A configuração explícita `VASH_PUBLIC_METRICS=1` permite
coleta remota. A ausência de um endereço verificável restringe o acesso
por padrão. O roteador aplica a mesma política em HTTP/1.1 e HTTP/2.
As páginas usam uma política de segurança de conteúdo compatível com
o Canvas, os scripts embutidos e o download de PNG.

## ADR 013 — Alocação e validação no HTTP/1.1

Após a análise sintática do Beast, uma passagem pelos campos verifica
Host, enquadramento e Expect. O buffer de trabalho de 4.096 bytes reserva
512 para campos curtos e 3.584 para leituras incrementais de corpo.
O recurso de memória do C++ aloca espaço adicional para cabeçalhos maiores
e libera tudo ao fim da requisição. Os limites de protocolo permanecem
os mesmos. O parser é destruído antes do recurso que sustenta seus campos.

## ADR 014 — Laboratórios no processo do Vash

Pulse e Arena usam os mesmos listeners, TLS e WebSocket do binário C++.
Isso permite medir o Vash sem misturar o custo de outro serviço. Os clientes
enviam pacotes sintéticos ou comandos de direção. O servidor mantém
uma sala por processo, num único executor, com até 100 vagas liberadas por
RAII. Replicar o processo cria salas distintas. Uma versão com múltiplas
threads precisará serializar o acesso à sala.

Cada comando válido recebe uma resposta. O cliente espera a resposta antes
do próximo envio. Um limite de 60 mensagens por segundo com rajada de 12
por conexão complementa os prazos de leitura e escrita. Pulse aceita de
8 a 4.096 bytes. Arena aceita seis bytes com sequência crescente e dois
eixos. O servidor determina o deslocamento, a posição e a pontuação. O
snapshot usa ordem de rede e contém sequência, vaga, ocupação e pontos
(8 bytes), seis bytes por nave (8 bits de vaga, 12 por coordenada e 16
de pontos) e quatro bytes da esfera.

O navegador usa a própria origem, exceto no domínio público da demonstração,
onde abre WSS diretamente no Fly. A verificação de Origin protege a integração
com navegadores. Clientes nativos podem omitir o campo. Não há autenticação.

O placar usa a biblioteca padrão Python e GoogleTest. O teste visual
complementar usa Node.js, playwright-core e Chrome locais. Essas ferramentas
não entram no binário nem na imagem. O CMake carrega a configuração fornecida
pelo Boost para evitar a advertência CMP0167 nas versões recentes.

## ADR 015 — Tempos de escrita locais e voláteis

O processo mantém dois buffers circulares de 256 durações em microssegundos
e totais de bytes, operações e escritas de pelo menos 1 ms. O relógio é
monotônico. A medição começa imediatamente antes de cada escrita HTTP e
termina quando a corrotina retoma após sucesso. O mesmo executor atualiza
e lê os buffers. Apenas a consulta ordena cópias e calcula os percentis
pelo posto superior. Não existe armazenamento por cliente ou por rota.

O endpoint local existente expõe os dados sem coletor, arquivo ou volume.
Consultas HTTP/1.1 ao endpoint não geram amostras de escrita. Em HTTP/2 a
unidade é o lote, que pode misturar streams e frames de controle. Os
contadores de requisições e conexões continuam incluindo a coleta.
