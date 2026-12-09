# G3.1 · GitHub Pages

O workflow existente do AMY Studio prepara `docs` e realiza um único upload de Pages. Ele passa a adicionar o laboratório em `docs/granular` no mesmo artefato, preservando o build WebAssembly, HTML e assets do Studio. A etapa testa o motor Native e gera WASM, presets, WAVs e manifesto do site. Todos os caminhos do laboratório são relativos.

A origem de publicação aceita é `refs/heads/main`, inclusive no disparo manual. O job mantém environment `github-pages`, permissões de Pages e a mesma serialização. A CI de granular de PR produz um artefato de avaliação sem credenciais de deploy.

A pilha #49–#53 e a G3.1 devem passar pelos merges revisados antes que a versão alcance main; uma regra de aprovação do environment ou configuração desativada também pode impedir o deploy. Verifique então `/amy/granular/`, MIME de `grain.wasm`, AudioWorklet, presets, fontes, upload, teclado, Freeze e exportação. O teste local HTTP cobre o fluxo Chrome sem atestar publicação.
