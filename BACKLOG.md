# Backlog

| Prioridade | Hipótese | Métrica alvo | Critério de aceite |
| --- | --- | --- | --- |
| 1 | Evidência independente dos limites de reset e de CONTINUATION pode complementar a configuração de nghttp2. | Segurança HTTP/2 | Evidência reproduzível dos dois controles, com isolamento, memória e conexões sob os tetos. |
| 2 | Um executor de benchmark com hardware estável reduz a dispersão da catraca. | RPS, p50, p95, p99 e RSS nos dois protocolos | Perfil aceito e duas rodadas consecutivas dentro de 5% em cada métrica. |
| 3 | Agregar escritas de frames HTTP/2 diminui chamadas de sistema durante a multiplexação. | RPS e p99 em h2load | Ganho de RPS de pelo menos 5%, p99 dentro da tolerância e h2spec verde. |
