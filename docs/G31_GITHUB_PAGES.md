# G3.1 Â· GitHub Pages

O workflow [Build and deploy AMY Studio and Granular Lab](../.github/workflows/deploy-pages.yml) prepara `docs` e realiza um Ãºnico upload de Pages. Ele passa a adicionar o laboratÃ³rio em `docs/granular` no mesmo artefato, preservando o build WebAssembly, HTML e assets do Studio. O job de build testa o motor Native, gera WASM, presets, WAVs e manifesto e testa o protocolo do AudioWorklet com o WASM empacotado. Todos os caminhos do laboratÃ³rio sÃ£o relativos.

A origem de publicaÃ§Ã£o aceita Ã© `refs/heads/main`, inclusive no disparo manual. O job mantÃ©m environment `github-pages`, permissÃµes de Pages e a mesma serializaÃ§Ã£o. A CI de granular de PR produz um artefato de avaliaÃ§Ã£o sem credenciais de deploy.

A pilha #49â€“#53 e a G3.1 devem passar pelos merges revisados antes que a versÃ£o alcance main; uma regra de aprovaÃ§Ã£o do environment ou configuraÃ§Ã£o desativada tambÃ©m pode impedir o deploy. Verifique entÃ£o `/amy/granular/`, MIME de `grain.wasm`, AudioWorklet, presets, fontes, upload, teclado, Freeze e exportaÃ§Ã£o. O teste local HTTP cobre o fluxo Chrome sem atestar publicaÃ§Ã£o.
