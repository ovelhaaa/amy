# G3 · Laboratório Native e WASM

Da raiz do repositório, use CMake, GCC ou Clang, Python 3.11+, Node 20+ e Emscripten 4.0.22. Ative a versão do Emscripten com `emsdk install 4.0.22` e `emsdk activate 4.0.22` e carregue o ambiente do SDK na sessão. O código de aplicação roda sem bibliotecas JS em produção. No Windows com Ninja/GCC use `-G Ninja -DCMAKE_CXX_COMPILER=g++`, e acrescente `.exe` ao executável nos comandos abaixo.

```sh
cmake -S labs/granular -B build/g3/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/g3/native
ctest --test-dir build/g3/native --output-on-failure
python labs/granular/lab.py --engine build/g3/native/grain_native fixtures build/g3/fixtures
python labs/granular/lab.py --engine build/g3/native/grain_native benchmark build/g3/benchmark
python labs/granular/lab.py --engine build/g3/native/grain_native render entrada.wav saida.wav --preset "Glass Pad"
python labs/granular/build_web.py build/g3/web --fixtures build/g3/fixtures
python -m http.server 8765 --bind 127.0.0.1 --directory build/g3/web
```

Abra `http://127.0.0.1:8765`, ative o áudio e toque no teclado, no MIDI ou no botão Play. O upload aceita PCM16 RIFF, mono/estéreo, 8–96 kHz, até 2.880.000 frames. O sample mantém sua taxa. Hold atua como pedal de sustain. Stop dispara release, Panic faz a rampa de segurança. O gravador captura até 60 s da saída real e exporta PCM16 estéreo na taxa do contexto. O JSON versão 1 salva parâmetros, preset, raiz, região, seed e perfil. Ele não incorpora o áudio. Selecione o WAV correspondente ao recuperar a configuração.

Para editar CSS/JS/HTML, rode novamente `build_web.py` ou copie os arquivos alterados de `labs/granular/web` para `build/g3/web`. A CLI aceita `--config` com o JSON versionado e suporta campos adicionais `seconds`, `rate`, `notes` ou uma lista `events`. Cada evento tem `[segundos, ação, ...argumentos]`. Exemplo de acorde simulado:

```json
{"version":1,"preset":"Glass Pad","seconds":3,"pool":16,"emitters":4,"seed":73,
 "events":[[0,"on",1,0,60,110],[0,"on",2,0,67,110],[1.5,"bend",2,4096],[2.5,"panic"]]}
```

O navegador compila o módulo fora do worklet. O processador instancia antes de aceitar PCM. A thread principal decodifica WAV e transfere chunks de até 8192 amostras com confirmação individual. Dois bancos prealocados permitem substituir a fonte por publicação única sem tocar no PCM ativo. O callback escreve diretamente o quantum solicitado e subdivide quanta acima de 1024 frames dentro da mesma chamada, sem FIFO adicional. O monitor pede snapshots a 10 Hz, fora de `process()`. O módulo usa memória linear fixa de 32 MiB e a gravação é prealocada quando acionada.

`build/g3/web` é a pasta estática de produção. O workflow G3 publica o build como artefato de CI. Com `--fixtures`, os WAVs renderizados aparecem no seletor Fonte, com manifesto disponível no rodapé. Caminhos relativos permitem hospedar em subdiretório. O Pages atual hospeda AMY Studio. Para uma publicação futura, o mesmo job de Pages pode preparar `docs/granular/` e incluí-lo no artefato de site. O fluxo G3 atual não faz deploy.
