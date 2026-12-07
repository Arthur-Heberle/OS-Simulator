# testes.md — Contrato de testes (o que "pronto" significa)

> **Para o Claude Code:** implemente estes testes em `simulador/tests.cpp` (executável `sim_tests`, sem Qt, sem GoogleTest). Os resultados dos cenários dourados foram **calculados à mão** a partir das definições de RM/EDF e da semântica de `design.md` §6. Se o seu motor discordar de um cenário, **não ajuste o teste para passar**: reexamine o cálculo, a semântica e avise o usuário com o tick exato da divergência.
> Notação: `tick:id` = tarefa que executa em `[tick, tick+1)` naquela CPU; `-` = CPU desligada. Ocorrências usam `x=k` conforme D3 (`Arrival`/`DeadlineMiss`/`Preemption`/`TieBreakDraw` em `x=k`; `Termination` em `x=k` no snapshot do instante em que a ocorrência conclui).

---

## 1. Harness

```cpp
// Macro mínima: não aborta no primeiro erro; conta falhas; main retorna != 0 se houver falha.
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fails; std::cerr << __FILE__ << ":" << __LINE__ << "  CHECK falhou: " #cond "\n"; } } while (0)
#define CHECK_EQ(a,b) CHECK((a) == (b))
```

- `tests.cpp` também contém `printGrid(const std::vector<SystemSnapshot>&, int maxTicks)`: imprime uma linha por tick (`tick | CPU1 CPU2 ...` com o ID da tarefa ou `-`) e a lista de ocorrências do instante. Use-a para depurar e para a Fase 3 (sem GUI).
- `runConfig(text)`: faz `parseConfig` → `Simulator::load` → `runToEnd` e devolve o histórico. As configs de teste são **strings embutidas** no arquivo (não criar arquivos extras: orçamento de 18).
- Helpers: `taskOn(history, tick, cpu)` (ID ou "-"), `countOcc(history, type, taskId)`, `occAt(history, tick, type)`.
- Rodar: `cmake --build build --target sim_tests && ./build/sim_tests` (a cada commit). Saída final: `N checks, M falhas`. `sim_tests --grid` imprime as grades de G1, G2 (RM e EDF) e G3. O completo leva ~35 s no build Release (fuzz de 10 000 sistemas + fuzz de 200 sistemas com edições); `sim_tests --rapido` roda 500 + 30 (~4 s, dia a dia). Antes de integrar na `main`, rodar o completo.

---

## 2. Cenários dourados (G1–G6)

Todas as tarefas: `ingresso`, `duracao`, `periodo`, `prazo` conforme a string. Quantum = 2 (ignorado). Semente = 1.

### G1 — RM, 1 CPU, folgado (também valida CPU desligada)
```
RM;2;1
1;FF0000;0;1;4;4
2;0000FF;0;2;6;6
```
Grade dos 12 primeiros ticks (CPU1): `0:1  1:2  2:2  3:-  4:1  5:-  6:2  7:2  8:1  9:-  10:-  11:-`
- Nenhum `DeadlineMiss` em toda a simulação. Nenhuma `Preemption`.
- Ocorrências: `Arrival` T1 em 0,4,8,12…; `Arrival` T2 em 0,6,12…; `Termination` T1 em 1,5,9; T2 em 3,8.
- CPU1: `CpuOff` em 3, `CpuOn` em 4, `CpuOff` em 5, `CpuOn` em 6, `CpuOff` em 9. `ticksOff` de CPU1 em [0,12) = 5 (ticks 3, 5, 9, 10 e 11).
- Cada tarefa tem exatamente 10 `Arrival`, 10 `Termination` e 1 `TaskFinished`.
- Utilização informativa: `U = 1/4 + 2/6 ≈ 0,583`.

### G2 — RM × EDF, 1 CPU, utilização alta (perda de prazo no RM)
Tarefas: `1;FF0000;0;2;5;5` e `2;0000FF;0;4;7;7` (U ≈ 0,971).

**RM** (`RM;2;1`) — primeiros 14 ticks: `0:1 1:1 2:2 3:2 4:2 5:1 6:1 7:2 8:2 9:2 10:1 11:1 12:2 13:2`
- T1 preempta T2 no instante 5: `Preemption` de T2 em 5.
- **`DeadlineMiss` de T2 em 7** (prazo absoluto 7, `remaining = 1`); `Termination` de T2 (1ª ocorrência) em **8**.
- `Arrival` de T2 em 7 com nota "enfileirada" (a ocorrência 1 ainda pendente); a ocorrência 2 só começa em 8.
- Nenhuma perda de prazo de T1 nos 14 primeiros ticks. T2 termina a 2ª ocorrência em 14 (prazo 14 ⇒ **não** perde).

**EDF** (`EDF;2;1`) — primeiros 14 ticks: `0:1 1:1 2:2 3:2 4:2 5:2 6:1 7:1 8:2 9:2 10:2 11:2 12:1 13:1`
- **Nenhuma** `DeadlineMiss` nos 14 primeiros ticks e **nenhuma** `Preemption` (em 5, T2 com prazo 7 é mais urgente que T1 com prazo 10; em 7 e 10 a tarefa em execução tem o menor prazo).
- `Termination` de T2 (1ª) em 6; de T1 (2ª) em 8; de T2 (2ª) em 12.

### G3 — EDF, 2 CPUs, empate total e sorteio determinístico
```
EDF;2;2
1;FF0000;0;2;4;4
2;00FF00;0;2;4;4
3;0000FF;0;2;4;4
```
- Instante 0: exatamente **2** tarefas `Running` (uma em cada CPU) e exatamente **2** `TieBreakDraw` (uma por tarefa escolhida). Quais duas depende de `tieHash`; o teste verifica só a estrutura.
- Ticks 2 e 3: só a terceira tarefa executa, na **CPU1** (menor índice livre; ambas ficam livres em 2); **CPU2 desligada** (`CpuOff` em 2). Sem `TieBreakDraw` em 2 (um único candidato).
- Em 4 todas ativam de novo: novo sorteio (2 ícones). O padrão se repete a cada 4 ticks. `ticksOff` de CPU2 em [0,8) = 4.
- **Determinismo:** mesma semente ⇒ histórico idêntico em duas execuções. Com semente 2 as invariantes estruturais acima continuam valendo.

### G4 — Desempate (1): quem está executando continua
```
EDF;2;1
1;FF0000;0;3;10;10
2;0000FF;1;3;10;9
```
T1 tem prazo absoluto 10; T2 chega em 1 com prazo relativo 9 ⇒ absoluto 10. Empate de chave no instante 1.
- Grade: `0:1 1:1 2:1 3:2 4:2 5:2` e CPU desligada em seguida (até o próximo período).
- **Nenhuma** `Preemption` em 1 e **nenhum** `TieBreakDraw` (critério 1 resolveu). T2 só começa em 3.
- Observação: aqui T1 também venceria pelo critério (3) (chegou antes), então o G4 sozinho **não isola** o critério (1). Por isso existe o G4b.

### G4b — Critério (1) isolado
```
RM;2;1
1;FF0000;0;4;10;10
2;00FF00;2;2;10;5
```
Mesmo período (chave do RM empatada). Em 2, T2 chega com prazo absoluto 7 < 10 de T1: o critério (2) escolheria T2, mas o (1) mantém T1, que já executa.
- Grade: `0:1 1:1 2:1 3:1 4:2 5:2 6:-`. **Nenhuma** `Preemption`; T2 termina em 6 (< 7), sem perda de prazo.
- Teste de mutação: removendo o critério (1) do código, o G4b falha.

### G5 — Edição manual (suspender/retomar) sobre G1
Procedimento: carregar G1; `stepForward` até `cursor == 4`; `applyEdit(Suspend, T1)`; `stepForward` até `cursor == 9`; `applyEdit(Resume, T1)`; `stepForward` até o instante 12.
- Após a 1ª edição: `history.size() == 5`; `snapshot[4].tasks[T1].state == Suspended`; `ManualEdit` em 4; CPU desligada no tick 4.
- Grade resultante dos ticks 4–11: `4:-  5:-  6:2  7:2  8:-  9:1  10:1  11:-`.
- `DeadlineMiss` de T1 em **8** (ocorrência 2: ativada em 4, prazo absoluto 8); `Arrival` de T1 em 8 (ocorrência 3 enfileirada, T1 ainda suspensa).
- Após `Resume` em 9: T1 executa a ocorrência 2 em `[9,10)` (conclui em 10, já com prazo perdido) e a ocorrência 3 em `[10,11)` (prazo absoluto 12 ⇒ não perde). T2 não é afetada.
- **Recusas** (`ok == false`, `message` não vazia e em português): `Suspend` em tarefa `Terminated`; `SetArrival` em tarefa já ingressada; `SetRemaining` com valor 0 ou > duração; `SetCpuCount` com 0 ou `MAX_CPUS+1`; `AddTask` com ID duplicado. Em toda recusa, `history` e `cursor` ficam **inalterados**.

### G6 — Retroceder/avançar e edição no passado
- Avançar 30, voltar 30, avançar 30 ⇒ cada `history[k]` é **idêntico** ao de uma execução direta (comparar via serialização textual do `SystemSnapshot`).
- `jumpTo(k)` para trás e para frente mantém `current().tick == k`.
- Voltar a `k = 10`, aplicar uma edição válida ⇒ `history.size() == 11` (futuro descartado) e a nova linha do tempo é determinística (rodar duas vezes dá o mesmo).

### Edição: casos extras (Fase 4)
- Duas edições no **mesmo** instante: a 2ª não apaga a 1ª. Edição no instante 0 (parte da `Config`).
- Cada `EditKind`: um caminho aceito e as recusas principais (design.md §9).
- `runToEnd`: termina; para no limite de instantes (e dá para continuar); para no limite de memória.
- **Fuzz de edições:** sequências aleatórias de avançar/voltar/pular/editar; toda recusa deixa `history`/`cursor` idênticos; invariantes no histórico inteiro; a mesma sequência dá o mesmo histórico.

---

## 3. Parser (P1–P14)

Cada caso passa a **string** a `parseConfig` e verifica `errors`/`warnings`/campos. Usar `\n` e `\r\n` conforme indicado. Nenhum caso pode lançar exceção.

| Cód. | Entrada (resumo) | Esperado |
|---|---|---|
| P1 | Caso feliz: `RM;2;2` + 3 tarefas periódicas válidas | `ok()`, 3 tarefas, algoritmo `RM`, quantum 2, 2 CPUs, cores normalizadas em maiúsculas |
| P2 | Mesmo arquivo com `\r\n` | Idêntico ao P1 |
| P3 | Mesmo arquivo com BOM UTF-8 no início | Idêntico ao P1 |
| P4 | Linhas com `;` final e sem `;` final misturadas (inclusive na linha do sistema) | Todas aceitas, mesmo resultado |
| P5 | `rM;2;1` / `edf;1;1`; cor `f0e0d0`; ID `a1` e `A1` na mesma tarefa | Algoritmo normalizado (`RM`, `EDF`); cor `F0E0D0`; (e `a1`/`A1` em tarefas diferentes ⇒ erro de duplicado, sem diferenciar caixa) |
| P6 | Linhas em branco, linhas só com espaços, espaços ao redor dos campos e de `;` | Ignoradas/aparadas; **nenhum erro** (A3.3.6) |
| P7 | Só 1 linha útil (apenas o sistema) | Erro: "o arquivo precisa ter ao menos 2 linhas…" |
| P8 | Algoritmo `XYZ` | Erro com a linha e a lista de algoritmos disponíveis |
| P9 | `qtde_cpus` = `0`, `65` (`MAX_CPUS+1`), `abc`, `1.5` | Erro em cada caso; `1` e `64` válidos |
| P10 | ID duplicado (inclusive `a1` × `A1`) | Erro citando as duas linhas |
| P11 | Cor `GG0000`, `FFF`, `1234567`; cor repetida; cor `000000`; cor `FFFFFF` | Erro "esperado RRGGBB" nos três primeiros; `#FF0000` tolerado; cor vazia ⇒ paleta automática (sem erro); repetida, quase preta ou quase branca ⇒ **aviso** e a tarefa recebe outra cor livre (D17) |
| P12 | Número inválido em cada campo (`ingresso=-1`, `duracao=0`, `periodo=x`, `periodo=-5`, `prazo=-2`, `duracao=1.5`) | Erro apontando **linha, campo e valor**; `periodo=-5` era erro no A (Q10); **no B** é esporádica (sem instantes: ignorada com aviso, D31) |
| P13 | `periodo=0` (aperiódica), ID `BS01` com período > 0, + 1 tarefa periódica válida | `ok()`; **no B** a aperiódica é simulada (período 0 no TCB, B1.2) e, como há `BS01`, vai para a fila de aperiódicas, com aviso; `BS01` é reconhecido como servidor (D37) e executa como periódica comum até o B2 (no A: aperiódica ignorada, D7, e `BS01` sem aviso, Q12); a válida carrega |
| P14 | Ida e volta: `parseConfig` → `serializeConfig` → `parseConfig` | Configs iguais; `lista_eventos` com `;` internos preservada; prazo vazio ⇒ preenchido com o período |

Casos extras de robustez: arquivo vazio; só espaços; 100 000 tarefas (tempo razoável); linha de 1 MB; bytes binários; só tarefas aperiódicas ⇒ carrega com aviso e termina no instante 0 (Fase 7); quantum 0 ⇒ carrega; UTF-16 (LE e BE) e ANSI ⇒ convertidos com aviso.

---

## 4. Invariantes (verificadas em **cada** snapshot, no fuzz e nos cenários)

1. Nº de tarefas `Running` ≤ nº de CPUs; cada `Running` está em **exatamente uma** CPU e cada CPU tem no máximo uma tarefa; `task.cpu == c ⇔ cpus[c].taskIndex == task` (espelho consistente).
2. **Conservação de trabalho (A1.2):** nunca existe tarefa `Ready` enquanto há CPU com `on == false`; CPU `on == false` ⇔ `taskIndex == -1`.
3. `jobs.front().remaining` nunca é negativo; só tarefas `Running` consomem tempo.
4. **Propriedade de prioridade (RM/EDF):** o conjunto `Running` é o top-M por chave entre os candidatos; nenhuma `Ready` tem chave **estritamente** melhor que alguma `Running`.
5. `tick` cresce de 1 em 1; `history[k].tick == k`.
6. Ao final: cada tarefa simulada tem `released == completed == 10`, 10 `Arrival`, 10 `Termination`, 1 `TaskFinished`, e `runTicks == 10 · duration`.
7. `Σ (ticksBusy + ticksOff)` de cada CPU = nº de ticks executados.
8. Uma ocorrência com `missed == true` teve `DeadlineMiss` registrado **uma única vez**.
9. **Determinismo:** duas execuções da mesma configuração/semente produzem históricos idênticos.
10. **Ida e volta:** `stepBack`/`stepForward`/`jumpTo` nunca alteram o conteúdo de `history[k]`.

## 5. Fuzz

Gerador com semente fixa (reproduzível): 10 000 sistemas com 1–12 tarefas, `periodo ∈ [2,20]`, `duracao ∈ [1,periodo]`, `ingresso ∈ [0,10]`, `prazo ∈ [1, 2·periodo]`, 1–4 CPUs, RM ou EDF, semente aleatória. Rodar até o fim verificando as invariantes de §4 a cada snapshot. Se uma falhar, imprimir a configuração mínima (string) que reproduz.

**Fuzz de edição** (`testEditFuzz`): 200 sistemas com sequências aleatórias de avançar, retroceder, pular para um instante e editar; toda recusa vem com motivo e não muda o estado, as invariantes valem em todo o histórico e a mesma sequência dá o mesmo resultado. **Versão B** (auditoria final, `testEditFuzz(…, true)`): cada sistema ganha um servidor de tipo sorteado (BS/PS/DS/SS), uma aperiódica e uma esporádica, e o `AddTask` também cria servidores e esporádicas (RG4, A1.5.2, A3.4 com os tipos do Projeto B).

## 6. Extensibilidade (A4.2)

`tests.cpp` registra um escalonador `FIFO` (menor `jobs.front().release` primeiro) via `registerScheduler`, roda uma simulação com `FIFO;2;1` e confere que (a) o parser o aceita, (b) o motor executa **sem nenhuma alteração** no código de `Simulator`.

## 7. Checklist manual da GUI (Fase 6/7)

> Fase 6: os itens marcados foram verificados por um teste roteirizado da janela (fora da entrega, com imagens de cada tela) e pela exportação sem janela a partir de uma cópia do `dist/` com `PATH` mínimo. Os desmarcados exigem hardware ou clique humano: fazer na Fase 7.

- [ ] Abrir config de pendrive, de outra partição, de pasta com espaço e acento, com nome arbitrário (A3.3.4). *(pasta com espaço e acento: verificado; outra partição (D:), com nome `minha config.cfg`: verificado na Fase 7; pendrive: teste físico pendente)*
- [x] Arquivo inválido: tela de erros com linha/campo/motivo; a janela não trava; nada é carregado.
- [x] Arquivo com tarefas aperiódicas: aviso claro de "ignoradas" (A4.4).
- [x] Passo a passo: avançar, retroceder, ir para tick N; o relógio acompanha (A1.5.2); o Gantt atualiza a cada passo (A2.3).
- [x] Edição válida (suspender/retomar/alterar prazo) e edição recusada com motivo (A3.4).
- [x] Modo completo mostra só o resultado final (A1.5.3); ao fim gera PNG + SVG da simulação inteira (A2.4); abrir o PNG e conferir que **não** é print da janela.
- [x] Ordem do eixo Y: menor ID colado no eixo X (A2.5); cores do arquivo; ausência de cor = pronta; preto pontilhado = suspensa (A2.1).
- [x] Legenda completa e todos os ícones distintos (RG3); CPU de cada execução visível (`CPUk`); CPUs desligadas visíveis e somadas no painel (A1.2).
- [x] 1 CPU e 64 CPUs; 200 tarefas; simulação de 100 000 ticks exporta sem travar *(64 CPUs + 200 tarefas: ~8 s; ~93 000 ticks: ~9 s)*. Zoom e rolagem fluidos *(Fase 7: Ctrl+roda e rolagem simuladas, pior caso 25 ms; conferir também com o mouse na defesa)*.
- [x] Fechar a janela durante o "play" não trava nem vaza.
- [ ] **Standalone (RG5):** gerar `dist/`, copiar para um caminho novo, rodar com `PATH` mínimo (Windows: `set PATH=C:\Windows\System32` e executar o `.exe`) e, idealmente, em VM/Windows Sandbox sem Qt instalado. *(cópia + PATH mínimo: verificado de novo na Fase 7, com a cópia limpa dos arquivos de `simulador/`; esta máquina não tem Windows Sandbox: falta testar num PC sem Qt)*

## 7b. Etapa B1 — aperiódicas e esporádicas (Projeto B)

Regra: sem servidor, aperiódicas/esporádicas concorrem direto com as periódicas (resposta do professor no canal da turma, 26/11/2026); com servidor (id `BSxx/PSxx/DSxx/SSxx`), esperam na fila de aperiódicas (D34, D35). Implementado em `tests.cpp` (`testParserSporadic`, `testAperiodicEngine`, `testAperiodicEdits`, `testAperiodicFuzz`).

**Parser:** aperiódica sem prazo (prazo 0, sem aviso de prazo); esporádica `10;1;-5;;0,5,12` ⇒ instantes `{0,5,12}`, prazo 5, primeira ativação em 10 (e `;;5` ⇒ 15); espaços e vírgula final tolerados; diferença igual ao mínimo é válida; `0,4,10` com `-5` ⇒ **aviso** citando "0 e 4", "4 tick(s)", "|periodo| = 5", o arquivo carrega e só a esporádica fica `ignored`, com o motivo (duas violações ⇒ dois avisos; instante repetido também viola; revisto na revisão final, D70); `9,0,4` com `-3` ⇒ ordenado com aviso; `x`, `-1` e `0;5` ⇒ erro de instante; lista vazia ⇒ ignorada com aviso; ida e volta preserva período negativo e instantes; aviso "concorrem" sem servidor e "fila de aperiódicas" com servidor; `serverTypeFromId`.

**Cenários (calculados à mão; notação de §2):**
| Cód. | Configuração | Esperado |
|---|---|---|
| B1-1 | `RM;2;1` · `1;;0;2;5;5` · `A;;0;4;0` | `0:1 1:1 2:A 3:A 4:A 5:1 6:1 7:A 8:- 9:- 10:1 11:1`; `Preemption` de A em 5; `Termination`+`TaskFinished` de A em 8; A sem prazo nunca perde; A na `readyQueue` em 0; `waitTicks` de A = 4; fim em 47 |
| B1-2 | `RM;2;1` · `1;;0;3;6;6` · `A;;1;1;0;2` | chave RM de A = prazo 2 < 6: `0:1 1:A 2:1 3:1 4:- 5:- 6:1`; `Preemption` de T1 em 1; prazo absoluto de A = 3 |
| B1-3 | `EDF;2;1` · `1;;0;2;4;4` · `A;;0;3;0` | `1 1 A A 1 1 A - 1 1`; `Preemption` de A em 4; A termina em 7 |
| B1-4 | `EDF;2;1` · `S;;10;1;-5;;0,5,12` | `Arrival` em 10, 15, 22; `Termination` em 11, 16, 23; `Dormant` em 12; prazo absoluto 20 na 2ª; fim em 23 |
| B1-5 (revisto no B2) | `RM;2;1` · `BS01;;0;1;4;4` · `A;;1;2;0` · `E;;2;1;-3;5;0,3` | o BS01 executa as duas na CPU livre: `0:- 1:A 2:E 3:A 4:- 5:E`; em 2, E (prazo absoluto 7) passa à frente de A (sem prazo), que é preemptada e continua presa ao BS01 (`servedBy`); `Dispatch` de E com nota "servidor BS01"; `Termination` de E em 3 e 6, de A em 4; BS01 termina em 6 (Q-B9); fim em 6. *Antes do B2:* A e E não executavam e a simulação parava em 37 por `stalled`. |
| B1-6 | `EDF;2;2` · `1;;0;2;4;4` · `A;;0;3;0` · `B;;1;1;0` | CPU1 `1 1 B - 1`, CPU2 `A A A - -`; B na `readyQueue` em 1 |
| Edição (revisto no B3 e na revisão final) | G1 + `AddTask` S (`5;1;-6;2;0,9`) no instante 3 | grade 3..15 `- 1 S 2 2 1 - - - 1 2 2 S`: no RM a esporádica tem a prioridade de \|periodo\| = 6 (D67), a mesma de T2, então em 14 T2 continua (critério 1 do A4.3) e S executa em 15; nenhuma preempção de T2; `Termination` de S em 6 e 16, `TaskFinished` em 16, sem perda de prazo. *Até a revisão* a chave era o prazo 2: grade `… 1 2 S 2`, S preemptava T2 em 14 e terminava em 15; `ActivateNow` e `SetPeriod` recusados; `SetArrival` desloca a 1ª ativação; `AddTask` com `0,1` recusado ("intervalo mínimo"; a tarefa ficaria ignorada, D70). *Até o B2* S era `5;1;-2;;0,2` (grade 3..9 `- 1 S 2 S 1 2`); no B3 ela é recusada pelo teste (U = 1,0833 > 0,7798, D50), e isso também é conferido |

**Invariantes novas** (verificadas em todo histórico): **11.** toda tarefa `Ready` está em exatamente uma fila; a `aperiodicQueue` só tem aperiódicas/esporádicas e só existe com servidor (no B2: menos as presas a um servidor, que não estão em fila global); **12.** com servidor, aperiódica/esporádica nunca está `Running` por conta própria (no B2: só dentro de um servidor vivo e `Running`, que a prendeu). A 6 usa `activationLimit` (10 / 1 / nº de instantes).

**Fuzz B1** (revisto no B2): 1000 sistemas (100 com `--rapido`) com periódicas + aperiódicas/esporádicas válidas, metade com um `BS1` depois das periódicas: invariantes 1–14; tudo termina com a invariante 6; com o BS as periódicas ficam idênticas às do sistema sem aperiódicas (B1.1); determinismo a cada 10.

## 7c. Etapa B2 — servidores BS, PS, DS e SS (Projeto B)

Regras: capítulo §2.8.1 + respostas do professor R3–R9 (`docs/respostas-professor-b.md`); decisões D39–D48. Implementado em `tests.cpp` (`testServerEngine`, `testServerEdits`, `testServerFuzz`). Os cenários B2-2 a B2-4 são as versões ×2 em ticks inteiros de `docs/projeto-b-teoria.md` §2.3–§2.5. Notação: grade da CPU1 de 0 em diante (`-` = desligada); "cap(k)" = `serverBudget` em `history[k]` (depois de processar o instante k, antes de consumir [k, k+1)).

| Cód. | Configuração | Esperado |
|---|---|---|
| B2-1 BS (Fig. 2.14) | `RM;2;1` · `A;;0;4;10;10` · `B;;0;8;20;20` · `C;;5;1;0` · `D;;12;1;0` · `BS01;;0;1;100;100` | `A A A A B B B B B B A A A A B B C D - -`; C termina em 17 (resposta 12), D em 18 (resposta 6); `aperiodicQueue` em 12 = `[C, D]`; C presa ao BS01 em 16; BS01 termina em 18; cap sempre 0; A e B idênticas ao sistema sem C, D e BS01 |
| B2-2 PS (Fig. 2.15 ×2) | `RM;2;1` · `PS01;;0;2;10;10` · `A;;0;8;20;20` · `B;;0;16;40;40` · `C;;10;2;0` · `D;;24;1;0` | `A×8 B B C C B×8 A×8 B B D B×4 -×5`; cap(0)=0 (sem pedido na ativação: perde tudo; PS `Dormant`), cap(10)=2, cap(11)=1, cap(12)=0, cap(24)=0 com D livre na `aperiodicQueue`, cap(30)=2, cap(31)=0 (fila esvaziou: perde a sobra 1); `Preemption` de B em 10, 20, 30; C termina em 12, D em 31 (resposta 7); `Arrival` do PS em 0, 10, 20, 30…; PS nunca perde prazo; PS termina em 100 |
| B2-3 DS (Fig. 2.16 ×2) | mesmo sistema com `DS01` | `A×8 B B C C B×8 A×4 D A×4 B×6 -×5`; cap(0)=cap(9)=2 (preservada), cap(11)=1, cap(12)=0, cap(20)=2, cap(25)=1, cap(29)=1, cap(30)=2 (volta ao máximo, não 3); `Preemption` de A em 24; D termina em 25 (resposta 1); sem perda de prazo em [0, 40) |
| B2-4 SS (Fig. 2.17 ×2) | `RM;2;1` · `A;;0;2;10;10` · `SS01;;0;5;20;20` · `B;;0;12;28;28` · `C;;9;2;0` · `D;;16;2;0` | `A A B×7 C A A C B B B D D B B A A -×6`; intervalo ativo: -1 em 8, 9 em 10 (a preempção por A não fecha), -1 em 13, 16 em 16, -1 em 18; reposições `(29,2)` em 13 e `(29,2)(36,2)` em 18; cap(9)=5, cap(10)=4, cap(13)=3, cap(18)=1, cap(28)=1, cap(29)=3, cap(35)=3, cap(36)=5; `Preemption` de C em 10; C termina em 13, D em 18 |
| B2-5 professor (R7–R9) | `RM;1;2` · `SS01;;0;5;10;10` · `A1;;5;3;0` · `A2;;5;3;0` | em 5 e 6 as duas executam (CPU1 A1, CPU2 A2); em 7 só A1 (`Preemption` de A2, nota "espera o servidor SS01"); cap 5, 3, 1, 0 em 5, 6, 7, 8; reposição `(15,5)` agendada em 8; A2 presa e `Ready` em 10, SS `Dormant`; cap(15)=5, A2 executa em 15 na CPU2 e termina em 16; reposição `(25,1)`; cap(25)=5; fim em 100 |
| B2-6 retirada exclusiva | `RM;1;2` · `DS01;;0;1;10;10` · `DS02;;0;3;20;20` · `A;;0;2;0` · `B;;0;2;0` | em 0 o DS01 (mais prioritário) retira A e o DS02 retira B; A preemptada em 1 (DS01 sem capacidade); B termina em 2; em 5 o DS02 tem cap 1 e está `Dormant`, A continua presa ao DS01, a fila está vazia e as duas CPUs desligadas; A termina em 11; A nunca executa pelo DS02 |
| B2-7 EDF (R4) | `T1;;0;2;5;5` · `DS01;;0;1;10;3` · `A;;0;1;0` | EDF: prazo do DS = 0 + 3 < 5 ⇒ `A T1 T1 -`; RM: período 10 > 5 ⇒ `T1 T1 A -` |

**Eventos de capacidade (D65, auditoria final):** `BudgetExhausted` do PS em 12 (B2-2; em 31 a sobra perdida sem pedido não gera o evento), do DS em 12 (B2-3), do SS em 8 (B2-5); `BudgetReplenished` do SS em 29 e 36 (B2-4, nota "+2: capacidade 3 de 5") e em 15 e 25 (B2-5); PS e DS nunca geram `BudgetReplenished` (repõem na ativação, que já tem `Arrival`).

**Edições (`testServerEdits`):** `SetRemaining` e `ActivateNow` no servidor recusados; `SetPeriod`/`SetDuration` no BS recusados ("Background Server"); `SetDuration` 2 no SS em 5 reduz a capacidade para 2; `Remove` do SS em 10 do B2-5 solta A2, que passa a concorrer direto (R2) e termina em 11; `AddTask` de `PS01` em 2 com uma aperiódica executando direto: ela passa a ser do PS01 no mesmo instante; SS suspenso em 8 com A2 presa: `runToEnd` para (`stalled`) com "suspensas (SS01)" e "A2"; ida e volta de 20 passos igual à execução direta.

**Invariantes novas:** **13.** capacidade do PS/DS/SS em [0, C]; **14.** nenhuma tarefa em duas CPUs, e um servidor ocupa no máximo tantas CPUs quanto a capacidade restante. A **1** passa a aceitar o servidor `Running` sem CPU própria (`cpu = -1`), desde que alguma CPU execute uma aperiódica presa a ele; a **2** também cobra o servidor pronto (inclusive o BS) com CPU desligada. A **6** trata o servidor à parte: termina uma vez, e o PS/DS/SS só depois de 10 ativações.

**Fuzz B2:** 1000 sistemas (100 com `--rapido`) com 0–3 periódicas, 1–3 servidores de tipo sorteado e 1–5 aperiódicas/esporádicas, RM/EDF, 1–3 CPUs: invariantes 1–14; tudo termina (nada trava) com a invariante 6; conservação do SS (`restante + reposições agendadas + consumo do intervalo aberto = C`); com só BS, as periódicas idênticas às do sistema sem aperiódicas; determinismo a cada 10.

## 7d. Etapa B3 — teste de escalonabilidade (Projeto B)

Regra: R10 (teto do algoritmo × nº de CPUs): EDF U ≤ m; RM U ≤ m·n(2^(1/n) − 1); decisões D49–D58. Implementado em `tests.cpp` (`testAdmission`, `testAdmissionEdits`). Números com 4 casas, como na mensagem.

**Como os testes antigos montam o sistema (D58):** `runConfig` e `loadSim` usam `parser::readConfig` (leitura sem o teste), porque G2, as figuras do capítulo (B2-2 a B2-4) e o fuzz passam do teto de propósito. Os testes do parser (`parse`) continuam com `parseConfig`, com o teste ligado, e nenhum resultado mudou. Só dois testes de `AddTask` foram revistos, porque o `AddTask` sempre passa pelo teste: em `testEditKinds` a tarefa nova (1, 5) agora é **recusada** (U = 0,7833 > 0,7798) e a aceita é (1, 10); em `testAperiodicEdits` a esporádica foi trocada (tabela da §7b).

| Cód. | Configuração | Esperado |
|---|---|---|
| Teto | `utilizationCeiling` | EDF m=1 → 1; EDF m=3 → 3; RM m=1: n=1 → 1, n=2 → 0,8284, n=3 → 0,7798; RM m=2, n=2 → 1,6569; FIFO m=2 → 2 |
| B3-1 professor, 1 CPU | `EDF;2;1` + t01..t05 do professor | t01..t04 aceitas (U = 0,3429 + 0,2 + 0,2 + 0,1176 = 0,8605); t05 recusada: aviso com "Linha 6", "U antes = 0,8605", "U com a tarefa = 1,0184 > teto EDF = m = 1", "n = 5", "C/T = 15/95 = 0,1579"; o arquivo carrega (`ok()`); t05 `ignored`, nunca chega e ninguém perde prazo |
| B3-2 professor, 2 CPUs | `EDF;2;2` + t01..t05 | todas aceitas (1,0184 ≤ 2); nenhum aviso de recusa |
| B3-3 RM | `RM;2;1` · A(20,100) · B(40,150) · C(100,350) · D(1,10) | A–C aceitas (Tab. 2.1 do capítulo: 0,7524 ≤ 0,7798); D recusada: 0,8524 > 1·4·(2^(1/4) − 1) = 0,7568. G2 (`RM;2;1`): T2 recusada (0,9714 > 0,8284); `RM;2;2`: aceita (teto 1,6569); `EDF;2;1`: aceita. EDF com U = 1 exato: aceita |
| B3-4 servidores | T1(2,10) · PS01(2,10) · DS01(1,10) · SS01(1,20) · BS01(9,10) | U = 0,55 e n = 4 (o BS não conta). `EDF;2;1` · T1(8,10) · PS01(3,10) · BS01(9,10): PS01 recusado ("servidor: C_s/T_s = 3/10 = 0,3000", 1,1000 > 1); BS01 aceito ("Background Server: não entra em U") |
| B3-5 esporádicas | `EDF;2;1` · T1(8,10) · E(3, −10) | sem servidor: E recusada ("esporádica sem servidor: C/\|periodo\| = 3/10"); com `BS01` antes de E: aceita e U = 0,8. `Utilization`: T1(8,10) + E(1,−10) = 0,9 (n = 2); entra um BS: 0,8 (n = 1) |
| B3-6 aperiódica | `EDF;2;1` · T1(10,10) · A(50, 0) | A aceita com U = 1 ("aperiódica sem servidor, execução única: não entra em U", Q-B11) |
| B3-7 todas recusadas | `EDF;2;1` · 1(5,4) | carrega, aviso "Nenhuma tarefa para simular", simulação termina em 0 |
| B3-8 AddTask | t01..t04 (`EDF;2;1`), instante 2 | `AddTask` t05 recusado: "U antes = 0,8605; U com a tarefa = 1,0184 > teto EDF = m = 1", histórico intacto; aperiódica A aceita com "'A' foi aceita"; depois de `Remove` t01, t05 aceita com U = 0,6755; com `SetCpuCount` 2 t05 é aceita, e `SetCpuCount` 1/`SetDuration` depois não reavaliam (D56) |

## 7e. Etapa B4 — estilo das células do Gantt (Projeto B)

Decisões D59–D64. Implementado em `tests.cpp` (`testGanttCells`), sobre a função pura `ganttCellOf` (`Model.h`), que decide o estilo de cada célula (tarefa × instante). O desenho com `QPainter` não tem teste automático: é conferido nas imagens exportadas por `sim_gui --exportar` (checklist abaixo).

| Caso | Esperado |
|---|---|
| B2-5 (professor, 2 CPUs) | em 5: SS01 `ServerRunning`, A1 e A2 `AperiodicRunning`; em 10: A2 presa ao SS sem capacidade = `Ready`, SS dormente = `None`; em 0: A1 ainda não chegou = `None`. Em **todo** instante: servidor `ServerRunning` ⇒ alguma CPU executa uma aperiódica com `servedBy` = ele; aperiódica `AperiodicRunning` ⇒ está numa CPU |
| B2-2 (PS) | em 0: A (periódica) `Running`, PS dormente `None`; em 10: PS `ServerRunning`, C `AperiodicRunning`, B preemptada `Ready` |
| B1-1 (sem servidor) | em 0: T1 `Running`, A `Ready`; em 2: A `AperiodicRunning` (também sem servidor, D60), T1 dormente `None` |
| TCB montado à mão | aperiódica ou servidor `Suspended` ⇒ `Suspended`; `Terminated` ⇒ `None`; servidor `Ready` ⇒ `Ready` (D61) |

**Conferência visual (PNG e SVG de `sim_gui --exportar`):** servidor executando = hachura "\" na cor dele; aperiódica/esporádica executando = cor sólida com borda tracejada preta e branca e `CPUk`; periódica = cor sólida com contorno fino; pronta = branco; CPU desligada = hachura "/" cinza; no painel de CPUs, "A1 (SS01)" quando o rótulo cabe; a legenda tem as duas entradas novas; as setas de chegada e término aparecem a cada ativação da aperiódica/esporádica (Q5); eixo Y decrescente por id (A2.5).

## 7f. Revisão final do B — correções D66–D72

Implementado em `tests.cpp` (`testReviewFixes`). Cada caso foi calculado à mão pela regra do capítulo e conferido contra um simulador independente escrito na revisão (Python, fora do repositório): 0 divergências em 6 945 sistemas sorteados (periódicas, aperiódicas sem servidor, servidores e só SS), 803 575 instantes.

| Cód. | Configuração | Esperado |
|---|---|---|
| R-1 SS pelo capítulo (D66) | `RM;2;1` · A(2, 5) · SS01(C=2, T=10) · C(ingresso 1, dur. 1, aperiódica) | A executa desde 0, então o SS já está ativo em 0 (`ssIntervalStart` = 0); C executa em 2 pelo SS; em 3 a CPU fica livre e o intervalo fecha: reposição `(10,1)`; cap(9) = 1, cap(10) = 2; `BudgetReplenished` só em 10. *Pela regra antiga* ("pedido pendente e capacidade") a reposição saía em 11 |
| R-2 intervalo único (D66) | `RM;2;1` · A(2, 4) · SS01(2, 10) · C(3, 1) · D(5, 1) | grade `A A - C A A D -`; o intervalo abre em 3 e continua aberto em 5 (A, mais prioritária, ocupa a CPU); uma reposição só, `(13,2)`; cap(12) = 0, cap(13) = 2. *Regra antiga:* +1 em 13 e +1 em 15 |
| R-3 sorteio (D71) | `RM;1;2` · T1(5, 10) · SS01(4, 20) · A1, A2 (dur. 2, ingresso 0) | nenhum `TieBreakDraw` (o SS está sozinho no grupo dele); em 0 as CPUs executam T1 e A1. G3 (empate real) continua com sorteio |
| R-4 DS no RM (D68) | T1(3, 10) + DS01(1, 5) | `load("RM")` = 0,3 (o DS sai de U); `ceiling("RM", 1)` = ln(2,2/1,4) = 0,4520; com m = 2, 0,9040; `load("EDF")` = 0,5. T2(2, 10) no RM com 1 CPU: **recusada** ("eq. [19]", "U periódica (sem os DS) com a tarefa = 0,5000 >"); no EDF e no RM com 2 CPUs: aceita. DS01 chegando depois de T1 + T2 (0,5): recusado, com "Deferrable Server: U_DS = C_s/T_s = 1/5 = 0,2000". Com PS01 no lugar do DS, T2 é aceita (PS e SS continuam como periódicas) |
| R-5 avisos do BS | `BS01;00FF00;0;7;3;` | só o aviso "Background Server"; nenhum aviso de duração maior que o período nem de "Usando o período"; prazo guardado = 3 |
| R-6 setas (D72) | exemplo do professor (SS) e um PS(2, 10) | `Arrival` do SS só em 0; do PS em 0, 10, 20 |
| R-7 AddTask (D70) | G1 + `AddTask` de esporádica `-5` sem instantes | recusada com "não seria simulada" |

O `exemplo_b.txt` não muda com as correções: mesma grade, reposições do SS01 em 12 e 22, fim em 111.

## 7g. Ids livres — D73

Implementado em `tests.cpp` (`testFreeIds`). Com o `Parser.cpp` anterior, 19 verificações falham.

| Cód. | Configuração | Esperado |
|---|---|---|
| ID-1 caracteres especiais | ids `T@1`, `@`, `tarefa #2!`, `a<b>&c`, `ação`, `X$%` (a última aperiódica) | carrega sem erro, nenhuma ignorada, simula até o fim; `serializeConfig` + `parseConfig` devolvem os mesmos ids |
| ID-2 caixa com acento | pares `ação`/`AÇÃO`, `Ñandu`/`ñANDU`, `ÿ1`/`Ÿ1`, `ā`/`Ā`, `ĺ`/`Ĺ`, `ž`/`Ž`, `ı`/`I` | erro de id repetido na linha 3, citando a linha 2. `a×`/`a÷` e `é`/`e` continuam ids diferentes |
| ID-3 arquivo ANSI | `ação` e `AÇÃO` em Windows-1252 | convertido para UTF-8 e o mesmo erro de id repetido |
| ID-4 Tela 4 | `AddTask` de `AÇÃO` com `ação` no sistema; depois `a<b>&c` | a primeira é recusada ("já é usado"); a segunda entra com o id intacto |

**Conferência na janela** (Qt offscreen, `sim_gui` real): com `T@1`, `a<b>&c` e `z<i>&w` (recusada pelo B3), o painel de estado mostra "Executando: a<b>&c" e "Ignoradas (não simuladas): z<i>&w", e o detalhe mostra o motivo da recusa com o id inteiro.

## 8. Qualidade de build

- Compila do zero em pasta limpa seguindo só os comentários do `CMakeLists.txt`, com `-Wall -Wextra -Wpedantic` **sem warnings**.
- `sim_tests` não depende de Qt (conferir: compila com `-DBUILD_GUI=OFF`).
- Contagem de arquivos de `simulador/` ≤ 18; nenhum `.zip`; nenhum caminho absoluto no código.
