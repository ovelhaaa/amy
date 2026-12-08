# G3 · Qualificação de bancada

Siga a identificação de placa, revisão, fiação, SD e rollback da [G2](G2_HARDWARE_QUALIFICATION.md). O perfil opt-in usa a infraestrutura Guition existente, PCM5102A para saída e ES8311 para captura. Nenhum GPIO, VBUS, SD ou strap de DAC foi escolhido nesta etapa.

```sh
pio run -d smk-p4 -e guition-editor-8-bench-granular-g3 -j 8
```

1. Valide a unidade, faça backup e grave segundo o procedimento da G2. No console USB Serial/JTAG confirme o boot e `engine status`. O valor ativo inicial esperado é 0 (AMY).
2. Execute `sample fixture`, confirme a fonte em `engine status`, selecione `engine pcm` e toque um acorde. Selecione `engine granular` durante uma nota. O valor ativo deve passar a 2, as notas antigas devem terminar e um novo acorde de quatro notas deve gerar emitters e grãos. Teste velocity, bend, pedal e desligamento do sustain.
3. Execute `grain freeze 1`, confirme a posição constante no status e ajuste `grain knob 4 30` durante a nota. Confirme que os grãos continuam. Volte com `grain freeze 0`. Execute `grain knob 2 92` e `grain knob 3 103` para induzir descartes e confirmar os contadores limitados.
4. Com notas e Freeze ativos, solicite uma substituição de fonte, depois volte para AMY. Confirme que a tabela de pertencimento não conserva notas antigas. Remova e reconecte SMK25, verifique Panic, teste `sample stop`, retire o SD e confirme que falhas não removem um PCM residente válido. Repita com falha de captura e baixa memória permitida pelo roteiro G2.
5. Por pelo menos 30 min, combine acordes, USB, SD e display. Registre underruns, heap interno, maior bloco, PSRAM, stack, clipes, descartes, tempo granular e prazo total. Exija zero underruns, notas presas e resets, com margem abaixo de 5,333 ms no caminho completo.
6. Compare os WAVs de referência com a saída física sob uma carga repetível. Faça a avaliação musical de continuidade, cliques, aspereza, acordes, estabilidade de pitch, posição, stereo/mono e diferentes schedulers. Registre os resultados por versão de firmware e versão de placa.

Todos os ensaios físicos desta página são **MANUAL**.
