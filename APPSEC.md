# Vash · revisão defensiva

O escopo desta revisão inclui o código do servidor, as duas páginas
embutidas, o Dockerfile e as configurações locais do Fly.io e da Vercel.
Os testes usam instâncias descartáveis. O resultado descreve esta versão
do código e precisa ser confirmado em cada publicação.

## Superfície pública

| Entrada | O que oferece | Controle e risco residual |
| --- | --- | --- |
| `/`, `/inicio`, `/app` | HTML incorporado ao binário, Canvas e exportação local | CSP restringe enquadramento, objetos, URL base e formulários. O JavaScript embutido ainda requer uma política específica para scripts. |
| `POST /` | Aceita um corpo limitado e retorna texto fixo | O corpo é consumido em blocos. Não há persistência nem sessão. |
| `/healthz` | Estado simples em JSON | Não incluir dados de versão, credenciais ou configuração interna. |
| `/metrics` | Contadores de tráfego, recusas e prazos | Agora exige par TCP local por padrão. Cabeçalhos do cliente não autorizam a leitura. |
| `/ws` | Eco de texto e binário via upgrade HTTP/1.1 | Limites por mensagem e prazo de leitura. Sem autenticação, sessão ou acesso a dados de outros usuários. |

O tráfego da demonstração passa pela Vercel e pelo proxy do Fly.io.
O endereço nativo do Fly também existe. Controles que devam valer nos
dois caminhos precisam chegar ao servidor. O TLS público termina nos
proxies. O TLS do próprio binário é exercitado separadamente pelo placar.
A demonstração do Órbita funciona sem WebSocket. O último teste do
upgrade pelo domínio da Vercel retornou 404, enquanto o endereço do Fly
aceitou o eco.

## Inventário da compilação local

No Ubuntu 24.04 do WSL, `dpkg-query -W libboost1.83-dev libnghttp2-dev libssl-dev`
registrou Boost `1.83.0-2.1ubuntu3.3`, nghttp2 `1.59.0-1ubuntu0.5` e
OpenSSL `3.0.13-0ubuntu3.18`. O `ldd` do binário Clang mostrou apenas
libc, libm e o carregador do sistema, além do vDSO. A atualização das
bibliotecas estáticas exige recompilação. A imagem do Fly.io e o build
via manifesto vcpkg têm processos de resolução próprios e podem divergir.

## Mudanças verificáveis

1. A porta publicada do contêiner entregava contadores a qualquer cliente.
   O padrão agora é responder 404 a clientes externos. Consulte as métricas
   em loopback dentro do mesmo namespace de rede. Use
   `VASH_PUBLIC_METRICS=1` apenas com acesso restrito pelo operador.
   Revise regras de proxies locais, pois uma conexão originada em loopback
   continua sendo local mesmo quando representa tráfego externo.
2. As páginas não declaravam restrições de enquadramento nem de inferência
   de tipo. Ambas as implementações HTTP agora emitem a mesma CSP e
   `X-Content-Type-Options: nosniff`, inclusive nas respostas reutilizadas.
3. Execute `make score` e confira os gates de corretude, conformidade,
   segurança, memória, fuzzing, observabilidade e deploy em `score.json`.
   O teste em Docker verifica a porta publicada. Os testes de transporte
   comparam o HTML e verificam a coleta local em HTTP/1.1, HTTPS, h2c e h2.

## Prioridades para a próxima publicação

- Verificar se a coleta de métricas ocorre na rede esperada antes de ativar
  a nova imagem. Confirmar saúde e cabeçalhos nos dois caminhos de entrada.
- Manter o limite global de conexões e medir a distribuição por cliente
  antes de definir cotas no proxy. Uma origem compartilhada por um proxy
  pode representar muitos clientes legítimos.
- Antes de aceitar dados privados no WebSocket, definir autenticação,
  autorização por mensagem, validação de origem para navegadores e
  limites de frequência. O eco atual é público.
- Registrar versões das bibliotecas estáticas por imagem e acompanhar
  avisos dos fornecedores. Atualizar a imagem e repetir o placar ao
  incorporar correções. Esta revisão não certifica a ausência de falhas
  nas dependências nem cobre permissões das contas de nuvem.

## Referências

O [modelo de segurança do Prometheus](https://prometheus.io/docs/operating/security/)
orienta a restrição de acesso ao monitoramento. A MDN descreve os efeitos de
[frame-ancestors](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/Content-Security-Policy/frame-ancestors)
e [nosniff](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/X-Content-Type-Options).
O [guia de WebSocket da OWASP](https://cheatsheetseries.owasp.org/cheatsheets/WebSocket_Security_Cheat_Sheet.html)
orienta a evolução do serviço de eco.
