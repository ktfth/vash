# Vash e interferência HTTP

O apêndice recebido acaba em R077 no meio da pergunta. Faltam R078–R105.
Cada hipótese é uma pergunta editorial abreviada. Catálogo indica apenas
identificação pelo título nos resultados de busca. Resumo inclui excertos
do original ou da página dos autores, sem leitura integral. As decisões
e os experimentos pertencem ao projeto.

## Leituras prioritárias em ordem

1. R055, resumo USITS, demanda HTTP sintética. Separar chegada e conclusão.
   Loopback compartilha hardware e não estabelece capacidade de produção.
2. R056, abstract do PDF, modelagem de objetos e referências. Fixar dois
   tamanhos para isolar o fator, sem simular uma população da Web.
3. R001, abstract, Flash e dados maiores que a memória. O projeto carrega
   arquivos no início, sem leitura fria na rota.
4. R002, abstract, servidor HTTP e roteador Gnutella. A separação por
   estágios ajuda a localizar espera, mas aqui não há filas entre executores.
5. R003, resumo USENIX, três arquiteturas de servidor. Manter accept
   individual porque a carga reutiliza sockets.
6. R015, resumo, simulação baseada em logs. Reutilizar TCP, sem inferir
   economia de RTT de Internet.
7. R016, resumo USITS, Apache em Linux e tamanhos de conexão. Comparar
   H1 por tamanho, sem substituir a ordem de respostas por prioridade.
8. R024, PDF, abstract e tabela 3 sobre Firefox e Chrome. A carga H2
   controla crédito, sem navegador, dependências visuais ou medida de PLT.
9. R036, resumo USITS, admissão sob sobrecarga. A linha de base já tem
   admissão fixa. Expiração em baixa carga não justifica controle adaptativo.
10. R049, abstract, comparação entre frameworks WebSocket Java. Distinguir
    eco de publicação, sem projetar resultados de JVM em Beast.
11. R054, resumo arXiv, serviço pub/sub MigratoryData. Não existe broker
    no caminho de eco do Vash.
12. R058, resumo Google Research, serviços distribuídos. Percentis de GET
    isolado não estimam a cauda de páginas compostas.

O experimento de prazo deriva da expiração local e do código de Vash.
Nenhum trabalho acima prescreve 32 KiB ou três segundos. Ver protocolo,
ambiente e critério de decisão no [relatório](interference.md).

| ID | Trabalho e fonte | Subsistema | Hipótese | Evidência | Aplicabilidade, decisão e ensaio ou adiamento |
|---|---|---|---|---|---|
| R001 | [Flash: An Efficient and Portable Web Server](https://www.scs.stanford.edu/nyu/03sp/sched/amped.pdf#page=1) | I/O | Arquivo frio bloqueia o loop? | Resumo L3 | Sem I/O frio em route, assets pré-carregados |
| R002 | [SEDA: An Architecture for Well-Conditioned, Scalable Internet Services](https://www.cs.cmu.edu/afs/cs/academic/class/15712-f08/www/readings/Welsh01.pdf#page=1) | I/O | Onde espera o handler? | Resumo L4 | Sem fila de handlers, medir espera antes de separar |
| R003 | [accept()able Strategies for Improving Web Server Performance](https://www.usenix.org/conference/2004-usenix-annual-technical-conference/acceptable-strategies-improving-web-server) | I/O | Quantos accepts por rodada? | Resumo L5 | async_accept individual, adiar rajada de aberturas |
| R004 | [Comparing and Evaluating epoll, select, and poll](https://cs.uwaterloo.ca/~brecht/papers/ols-2004.pdf#page=1) | I/O | Custo com 90% ociosos? | Catálogo | Asio abstrai backend, falta perfil ocioso |
| R005 | [Capriccio: Scalable Threads for Internet Services](https://web.stanford.edu/class/archive/cs/cs240/cs240.1036/readings/capriccio-sosp-2003.pdf#page=1) | I/O | Memória por tarefa suspensa? | Catálogo | Corrotinas atuais, sem variante por thread |
| R006 | [IO-Lite: A Unified I/O Buffering and Caching System](https://www.usenix.org/conference/osdi-99/io-lite-unified-io-buffering-and-caching-system) | I/O | Cópias até o socket? | Catálogo | H1 usa span e H2 memcpy, falta perfil de cópias |
| R007 | [Scalable Kernel Performance for Internet Servers Under Realistic Loads](https://www.usenix.org/conference/1998-usenix-annual-technical-conference/scalable-kernel-performance-internet-servers) | I/O | Kernel com conexões curtas e faltas? | Catálogo | Keep-alive quente não reproduz faltas |
| R008 | [Resource Containers: A New Facility for Resource Management in Server Systems](https://www.usenix.org/conference/osdi-99/presentation/resource-containers-new-facility-resource-management-server-systems) | I/O | Contabilidade individual? | Catálogo | RSS e CPU por processo, evitar labels por cliente |
| R009 | [Evaluating Network Processing Efficiency with Processor Partitioning and Asynchronous I/O](https://www.labs.hpe.com/techreports/2005/HPL-2005-211R1.pdf#page=1) | I/O | Afinidade reduz migrações? | Catálogo | Fixar afinidade no ensaio, não inferir ganho |
| R010 | [mTCP: a Highly Scalable User-level TCP Stack for Multicore Systems](https://www.usenix.org/conference/nsdi14/technical-sessions/presentation/jeong) | I/O | TCP domina CPU? | Catálogo | Sem evidência de saturação TCP |
| R011 | [Kernel Support for Faster Web Proxies](https://atc.usenix.org/legacy/publications/library/proceedings/usenix03/tech/full_papers/rosu/rosu_html/index.html) | I/O | Custo de encaminhamento? | Catálogo | Gateway fora da rota medida |
| R012 | [QStack: Re-architecting User-space Network Stack to Optimize CPU Efficiency and Service Quality](https://arxiv.org/abs/2210.08432) | I/O | Como repartir CPU? | Catálogo | Executor único, sem pilha própria |
| R013 | [Fast Userspace Networking for the Rest of Us](https://arxiv.org/abs/2502.09281) | I/O | CPU em syscalls de rede? | Catálogo | Faltam amostras de kernel |
| R014 | [uringscope: Portable, Low-Overhead Observability for io_uring](https://arxiv.org/abs/2606.15137) | I/O | Tempo de conclusão? | Catálogo | Sem ring, adiar a P2 |
| R015 | [The Case for Persistent-Connection HTTP](https://www.cs.cmu.edu/~dragnet/15744/papers/persistent.pdf#page=1) | HTTP | Quanto amortiza TCP? | Resumo L6 | Reutilizar conexões para controlar abertura |
| R016 | [Connection Scheduling in Web Servers](https://www.usenix.org/conference/usits-99/connection-scheduling-web-servers) | HTTP | Escrita persistente monopoliza? | Resumo L7 | Comparar H1 com e sem leitor lento |
| R017 | [Network Performance Effects of HTTP/1.1, CSS1, and PNG](https://www.w3.org/Protocols/HTTP/Performance/Pipeline) | HTTP | Tempo abrindo conexões? | Catálogo | Objetos fixos, sem navegador |
| R018 | [How Speedy is SPDY?](https://www.usenix.org/conference/nsdi14/technical-sessions/wang) | HTTP | Sensibilidade ao RTT? | Catálogo | SPDY histórico fora do servidor |
| R019 | [The Effect of Network and Infrastructural Variables on SPDY's Performance](https://arxiv.org/abs/1401.6508) | HTTP | Proxy altera ganho? | Catálogo | Sem proxy ou SPDY |
| R020 | [Demystifying Mobile Web Browsing under Multiple Protocols](https://arxiv.org/abs/1712.00237) | HTTP | Carga móvel mais curta? | Catálogo | Loopback não simula rádio |
| R021 | [Domain-Sharding for Faster HTTP/2 in Lossy Cellular Networks](https://arxiv.org/abs/1707.05836) | HTTP | Efeito da perda? | Catálogo | Sem perda induzida |
| R022 | [To HTTP/2, or Not To HTTP/2, That Is The Question](https://arxiv.org/abs/1507.06562) | HTTP | Negociação prevê ganho? | Catálogo | Prior knowledge fixa protocolo, sem ALPN |
| R023 | [Are HTTP/2 Servers Ready Yet?](https://www4.comp.polyu.edu.hk/~csxluo/H2Scope.pdf#page=1) | HTTP | Concorrência entre clientes? | Catálogo | Comparar same e split |
| R024 | [HTTP/2 Prioritization and its Impact on Web Performance](https://speeder.edm.uhasselt.be/www18/files/h2priorities_mwijnants_www2018.pdf#page=1) | HTTP | 1 KiB progride durante 8 MiB? | Resumo L8 | Manter crédito global em same, testar progresso |
| R025 | [The Impact of HTTP/2 on the Service Efficiency of E-commerce Websites](https://trepo.tuni.fi/bitstream/handle/10024/214653/The_Impact_of_HTTP2_on_the_Service_Efficiency_2018.pdf?isAllowed=y&sequence=1#page=1) | HTTP | Imagens competem com API? | Catálogo | Mistura sintética, falta página real |
| R026 | [MP-H2: A Client-only Multipath Solution for HTTP/2](https://web.eecs.umich.edu/~zmao/Papers/mobicom19.pdf#page=1) | HTTP | Escolha do caminho domina? | Catálogo | Rota única local |
| R027 | [How HTTP/2 Pushes the Web: An Empirical Study of HTTP/2 Server Push](https://opendl.ifip-tc6.org/db/conf/networking/networking2017/1570332989.pdf#page=2) | HTTP | Bytes especulativos inúteis? | Catálogo | Push ausente, histórico |
| R028 | [A study of HTTP/2's Server Push Performance Potential](https://arxiv.org/abs/2207.05885) | HTTP | Benefício a frio? | Catálogo | Push ausente, sem cliente compatível |
| R029 | [Is the Web ready for HTTP/2 Server Push?](https://www.torstenzimmermann.com/publication/2018-zimmermann-webready/2018-zimmermann-webready.pdf#page=1) | HTTP | Redundância do push? | Catálogo | Push ausente, sem cache do navegador |
| R030 | [Multi-Source Multi-Path HTTP (mHTTP): A Proposal](https://arxiv.org/abs/1310.2748) | HTTP | Ranges entre origens? | Catálogo | Origem única |
| R031 | [Efficient HTTP based I/O on very large datasets for high performance computing with the libdavix library](https://arxiv.org/abs/1410.4168) | HTTP | Ranges concorrentes? | Catálogo | Sem handler Range nas rotas de teste |
| R032 | [Energy-Efficient Data Transfer Algorithms for HTTP-Based Services](https://arxiv.org/abs/1707.05730) | HTTP | Lotes evitam reconectar? | Catálogo | Sem medidor de energia |
| R033 | [Energy consumption of smartphones and IoT devices when using different versions of the HTTP protocol](https://www.sciencedirect.com/science/article/pii/S1574119223001293) | HTTP | Energia por versão? | Catálogo | Sem dispositivo móvel |
| R034 | [An Empirical Study of the Cost of DNS-over-HTTPS](https://arxiv.org/abs/1909.06192) | HTTP | Peso de HTTPS no DoH? | Catálogo | Sem resolvedor DoH |
| R035 | [Performance Comparison of HTTP/3 and HTTP/2: Proxy vs. Non-Proxy Environments](https://arxiv.org/abs/2409.16267) | HTTP | Proxy inverte ranking? | Catálogo | H3 ausente, adiar a P2 |
| R036 | [Adaptive Overload Control for Busy Internet Servers](https://www.usenix.org/conference/usits-03/adaptive-overload-control-busy-internet-servers) | Admissão | Fila ou demora para admitir? | Resumo L9 | Manter teto fixo de 128, sem evidência para adaptação |
| R037 | [Kernel Mechanisms for Service Differentiation in Overloaded Web Servers](https://www.usenix.org/conference/2001-usenix-annual-technical-conference/kernel-mechanisms-service-differentiation) | Admissão | Rota leve disponível? | Catálogo | Medir small durante large |
| R038 | [Overload Control for µs-scale RPCs with Breakwater](https://www.usenix.org/conference/osdi20/presentation/cho) | Admissão | Créditos evitam expiração? | Catálogo | Sem RPC ou protocolo de créditos |
| R039 | [A Combined LIFO-Priority Scheme for Overload Control of E-commerce Web Servers](https://arxiv.org/abs/cs/0611087) | Admissão | Expira antes de executar? | Catálogo | Sem fila de despacho para reordenar |
| R040 | [Handling Flash Crowds from your Garage](https://www.usenix.org/conference/2008-usenix-annual-technical-conference/handling-flash-crowds-your-garage) | Admissão | Mesmo objeto altera capacidade? | Catálogo | Pico sobre small, sem variação de chave |
| R041 | [Flash crowds and denial of service attacks: characterization and implications for CDNs and web sites](https://condor.depaul.edu/dmumaugh/readings/handouts/SE435/flash-dos-cdns.pdf#page=1) | Admissão | Tempo de recuperação? | Catálogo | Testar recuperação após pico |
| R042 | [Handling Flash-Crowd Events to Improve the Performance of Web Applications](https://arxiv.org/abs/1410.2834) | Admissão | Qual teto mantém vazão? | Catálogo | Medir recusas com teto atual |
| R043 | [Load Balancer Tuning: Comparative Analysis of HAProxy Load Balancing Methods](https://arxiv.org/abs/2212.14198) | Admissão | Keep-alive altera p99? | Catálogo | Sem HAProxy |
| R044 | [Load Balancing Guardrails: Keeping Your Heavy Traffic on the Road to Low Response Times](https://arxiv.org/abs/1905.03439) | Admissão | Como distribuir carga cara? | Catálogo | Worker único |
| R045 | [A Statistical Mechanical Load Balancer for the Web](https://journals.aps.org/pre/abstract/10.1103/PhysRevE.71.046133) | Admissão | Conexões representam custo? | Catálogo | Sem distribuição entre workers |
| R046 | [XLB: A High Performance Layer-7 Load Balancer for Microservices using eBPF-based In-kernel Interposition](https://arxiv.org/abs/2602.09473) | Admissão | Acréscimo de L7? | Catálogo | Sem balanceador L7 |
| R047 | [Communicating and Displaying Real-Time Data with WebSocket](https://ieeexplore.ieee.org/abstract/document/6197172/?signout=success) | WS | Frequência mínima? | Catálogo | Eco sem publicação periódica |
| R048 | [Websocket to Support Real Time Smart Home Applications](https://www.sciencedirect.com/science/article/pii/S187705091931172X) | WS | Quantos ociosos cabem? | Catálogo | 128 é teto de admissão, falta curva RSS |
| R049 | [Performance Comparison and Evaluation of WebSocket Frameworks: Netty, Undertow, Vert.x, Grizzly and Jetty](https://hoticn.com/files/hoticnPapers/003-paper%209.pdf#page=1) | WS | Eco equivale a broadcast? | Resumo L10 | Testar eco separado, sem ranking de runtimes |
| R050 | [Comparing the Performance of Polling and Websocket Approaches for Small-Scale Real-Time Web Applications](https://ieeexplore.ieee.org/abstract/document/11709522) | WS | Custo de polling? | Catálogo | Sem polling equivalente |
| R051 | [Performance Analysis of Web Systems Based on XMLHttpRequest, Server-Sent Events and WebSocket](https://www.researchgate.net/publication/314642135_Performance_Analysis_of_Web_Systems_Based_on_XMLHttpRequest_Server-Sent_Events_and_WebSocket) | WS | SSE economiza bytes? | Catálogo | SSE do gateway não equivale a eco |
| R052 | [An Empirical Study of Power Consumption of Web-Based Communications in Mobile Phones](https://portaldelainvestigacion.uma.es/documentos/6624699bdc30f904d76a1fa0) | WS | Energia de heartbeat? | Catálogo | Sem medição móvel |
| R053 | [HTML5 WebSocket protocol and its application to distributed computing](https://arxiv.org/abs/1409.3367) | WS | Desconexão interrompe trabalho? | Catálogo | Testar fechamento WS, sem jobs distribuídos |
| R054 | [Reliable Messaging to Millions of Users with MigratoryData](https://arxiv.org/abs/1712.09876) | WS | Lento atrasa tópico? | Resumo L11 | Arena responde por solicitação, sem tópico |
| R055 | [Measuring the Capacity of a Web Server](https://www.usenix.org/conference/usits-97/measuring-capacity-web-server) | Medição | Gerador acompanha oferta? | Resumo L1 | Escada, oferta e CPU do gerador |
| R056 | [Generating Representative Web Workloads for Network and Server Performance Evaluation](https://citeseerx.ist.psu.edu/document?doi=f867b8511f97352e673eb09138cc199881b17846&repid=rep1&type=pdf#page=1) | Medição | Mistura altera resultado? | Resumo L2 | Dois tamanhos controlados, não extrapolar popularidade |
| R057 | [Measuring the Behavior of a World-Wide Web Server](https://cis.bentley.edu/dyates/Research/Almeida1997_Measuring_HPN.pdf#page=1) | Medição | Tempo por etapa? | Catálogo | TTFB e escrita, sem decomposição completa |
| R058 | [The Tail at Scale](https://research.google/pubs/the-tail-at-scale/) | Medição | Cauda de respostas dependentes? | Resumo L12 | Medir p99 individual, sem composição de páginas |
| R059 | [Realistic Traffic Generation for Web Robots](https://arxiv.org/abs/1712.05813) | Medição | Robôs mudam distribuição? | Catálogo | Duas URLs fixas, sem crawler |
| R060 | [An Open-Source Benchmark Suite for Cloud and IoT Microservices](https://arxiv.org/abs/1905.11055) | Medição | Custo das dependências? | Catálogo | Sem upstream nas rotas |
| R061 | [Taming Performance Variability caused by Client-Side Hardware Configuration](https://arxiv.org/abs/2410.11554) | Medição | CPU do gerador limita? | Catálogo | Fixar CPU e rejeitar gerador saturado |
| R062 | [Throughput per Megabyte: A Pilot Benchmark of Language-Stack Efficiency for Self-Hosted HTTP Services on a Raspberry Pi 5](https://arxiv.org/abs/2609.11932) | Medição | Vazão por MiB? | Catálogo | Registrar RSS, hardware diferente |
| R063 | [Measuring Round-Trip Response Latencies Under Asymmetric Routing](https://arxiv.org/abs/2505.14358) | Medição | RTT assimétrico? | Catálogo | Loopback simétrico |
| R064 | [About Microservices, Containers and their Underestimated Impact on Network Performance](https://arxiv.org/abs/1710.04049) | Medição | Custo do contêiner? | Catálogo | WSL sem comparação nativa |
| R065 | [Benchmarking Web API Quality -- Revisited](https://arxiv.org/abs/1903.07712) | Medição | Erros sob alta vazão? | Catálogo | Validar conteúdo e separar falhas |
| R066 | [GHTraffic: A Dataset for Reproducible Research in Service-Oriented Computing](https://zenodo.org/records/1034573) | Medição | Métodos representativos? | Catálogo | Apenas GET, falta traço real |
| R067 | [Evaluating the SiteStory Transactional Web Archive With the ApacheBench Tool](https://arxiv.org/abs/1209.1811) | Medição | Custo de arquivar? | Catálogo | Sem arquivamento |
| R068 | [Web Caching and Zipf-like Distributions: Evidence and Implications](https://pages.cs.wisc.edu/~cao/papers/zipf-implications.html) | Cache | Popularidade favorece cache? | Catálogo | Sem cache de resposta com expulsão |
| R069 | [The Measured Performance of Content Distribution Networks](https://www.sciencedirect.com/science/article/pii/S0140366400003157) | Cache | Origem ou borda? | Catálogo | Sem CDN |
| R070 | [Summary Cache: A Scalable Wide-Area Web Cache Sharing Protocol](https://pages.cs.wisc.edu/~cao/papers/summary-cache/share.html) | Cache | Custo de falta remota? | Catálogo | Sem cache remoto |
| R071 | [Improving Web Server Performance by Caching Dynamic Data](https://www.usenix.org/conference/usits-97/improving-web-server-performance-caching-dynamic-data) | Cache | Acertos com invalidação? | Catálogo | Sem invalidação dinâmica |
| R072 | [Caching HTTP 404 Responses Eliminates Unnecessary Archival Replay Requests](https://arxiv.org/abs/2212.00760) | Cache | TTL negativo útil? | Catálogo | Sem replay nem cache negativo |
| R073 | [Dynamic Web File Format Transformations with Grace](https://arxiv.org/abs/cs/0512068) | Cache | Pré-calcular variantes? | Catálogo | Sem negociação de variantes |
| R074 | [Client Error Clustering Approaches in Content Delivery Networks (CDN)](https://arxiv.org/abs/2210.05314) | Cache | Erros agrupados por rota? | Catálogo | Sem intermediário |
| R075 | [Cache policies for cloud-based systems: To keep or not to keep](https://arxiv.org/abs/1312.0499) | Cache | Bytes úteis por MiB? | Catálogo | Conjunto fixo em memória |
| R076 | [Dynamic web cache publishing for IaaS clouds using Shoal](https://iopscience.iop.org/article/10.1088/1742-6596/513/3/032035) | Cache | Workers recebem versões antigas? | Catálogo | Sem workers independentes |
| R077 | [The Era of TLS 1.3: Measuring Deployment and Use with Active and Passive Methods](https://arxiv.org/abs/1907.12762) | TLS | Versão negociada? (texto incompleto) | Catálogo | TLS desligado na carga, manter E2E TLS |
