# Backlog

| Prioridade | Hipótese | Métrica alvo | Critério de aceite |
| --- | --- | --- | --- |
| 0 | Medir tempo em fila por conexão e por cliente ajuda a separar o custo do servidor da variação de agendamento. | p99 HTTP/1.1 | Duas execuções consecutivas de `make score` dentro da tolerância do perfil, com a mesma carga e afinidade. |
| 1 | Um runner de CI com hardware estável permite comparar a mesma carga em cada PR. | RPS, p50, p95, p99 e RSS nos dois protocolos | Perfil do CI aceito em commit separado e duas rodadas dentro de 5% por métrica. |
| 2 | A versão de nghttp2 pode evoluir com testes permanentes de compatibilidade. | Conformidade | 146 casos do h2spec aprovados com a nova versão e limites em memória verdes. |
| 3 | Um teste de navegador no CI pode detectar regressões visuais do Órbita. | Corretude de /app | Validar controles e exportação em duas larguras de tela. |
| 4 | Uma coleta por cliente no proxy pode orientar cotas que preservem acesso legítimo. | Disponibilidade | Medir conexões por origem em ambiente controlado e validar o acesso concorrente de clientes distintos. |
| 5 | Executar os exemplos da documentação no CI detecta mudanças de contrato. | Corretude dos exemplos | Conferir automaticamente as respostas documentadas de saúde, métricas e eco a cada mudança de rota. |
| 6 | Uma política de scripts por hash pode restringir o JavaScript das páginas embutidas. | AppSec | Aprovar os dois scripts no build e testar as duas páginas e o PNG em navegador sem violações de CSP. |
