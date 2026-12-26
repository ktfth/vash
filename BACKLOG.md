# Backlog

| Prioridade | Hipótese | Métrica alvo | Critério de aceite |
| --- | --- | --- | --- |
| 0 | Comparar os percentis de escrita de /metrics com o RTT sob taxa controlada pode localizar a origem dos picos de HTTP/2. | p95 e p99 de HTTP/2 | Medir sob três taxas, conferir o avanço dos contadores e obter p95 ≤ 3.830 µs e p99 ≤ 7.042 µs em duas execuções completas, sem regressões nas demais métricas. |
| 0 | Medir tempo em fila por conexão e por cliente ajuda a separar o custo do servidor da variação de agendamento. | p99 HTTP/1.1 | Duas execuções consecutivas de `make score` dentro da tolerância do perfil, com a mesma carga e afinidade. |
| 1 | Um runner de CI com hardware estável permite comparar a mesma carga em cada PR. | RPS, p50, p95, p99 e RSS nos dois protocolos | Perfil do CI aceito em commit separado e duas rodadas dentro de 5% por métrica. |
| 2 | A versão de nghttp2 pode evoluir com testes permanentes de compatibilidade. | Conformidade | 146 casos do h2spec aprovados com a nova versão e limites em memória verdes. |
| 3 | Um teste de navegador no CI pode detectar regressões visuais do Órbita. | Corretude de /app | Validar controles e exportação em duas larguras de tela. |
| 4 | Uma coleta por cliente no proxy pode orientar cotas que preservem acesso legítimo. | Disponibilidade | Medir conexões por origem em ambiente controlado e validar o acesso concorrente de clientes distintos. |
| 5 | Executar os exemplos da documentação no CI detecta mudanças de contrato. | Corretude dos exemplos | Conferir automaticamente as respostas documentadas de saúde, métricas e eco a cada mudança de rota. |
| 6 | Uma política de scripts por hash pode restringir o JavaScript das páginas embutidas. | AppSec | Aprovar os scripts no build e testar as quatro páginas, os WebSockets e o PNG sem violações de CSP. |
| 7 | Um perfil exclusivo para WebSocket pode detectar regressões que o HTTP não mede. | RTT p99, RSS e cadência em sala cheia | Medir cinco rodadas sem compilação concorrente, estimar dispersão e aceitar uma referência reproduzível em commit separado. |
| 8 | O teste de navegador pode impedir regressões no ciclo de vida das sessões. | Mensagens após pausa, vagas ocupadas | Executar tests/e2e/labs.cjs em CI com Chrome fixado e verificar pausa, movimento e saída em toda mudança de interface. |
