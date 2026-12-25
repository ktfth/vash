# Backlog

| Prioridade | Hipótese | Métrica alvo | Critério de aceite |
| --- | --- | --- | --- |
| 1 | Um runner de CI com hardware estável permite comparar a mesma carga em cada PR. | RPS, p50, p95, p99 e RSS nos dois protocolos | Perfil do CI aceito em commit separado e duas rodadas dentro de 5% por métrica. |
| 2 | A versão de nghttp2 pode evoluir com testes permanentes de compatibilidade. | Conformidade | 146 casos do h2spec aprovados com a nova versão e limites em memória verdes. |
| 3 | Um teste de navegador no CI pode detectar regressões visuais do Órbita. | Corretude de /app | Validar controles e exportação em duas larguras de tela. |
| 4 | Agregar escritas de frames HTTP/2 diminui chamadas de sistema durante a multiplexação. | RPS e p99 em h2load | Ganho de RPS de pelo menos 5%, p99 dentro da tolerância e h2spec verde. |
| 5 | Executar os exemplos da documentação no CI detecta mudanças de contrato. | Corretude dos exemplos | Conferir automaticamente as respostas documentadas de saúde, métricas e eco a cada mudança de rota. |
