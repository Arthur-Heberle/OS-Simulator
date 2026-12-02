# Projeto B — Explicação das etapas (para a defesa)

> Documento vivo: cada etapa do Projeto B acrescenta uma seção. Escrito para um colega de turma que precisa explicar o código oralmente. As decisões citadas (D31…) estão também na tabela do `docs/design.md` §4; os requisitos (B1.x) estão em `docs/enunciado.md`.

## Índice
1. [Etapa B1 — Tarefas aperiódicas e esporádicas](#etapa-b1--tarefas-aperiódicas-e-esporádicas)
2. [Etapa B2 — Servidores (BS, PS, DS, SS)](#etapa-b2--servidores-bs-ps-ds-ss)
3. Etapa B3 — Teste de escalonabilidade *(a fazer)*
4. [Etapa B4 — Visualização de servidores e aperiódicas no Gantt](#etapa-b4--visualização-de-servidores-e-aperiódicas-no-gantt)

---

## Etapa B1 — Tarefas aperiódicas e esporádicas

### 1. O que o enunciado pede
- **B1** — o simulador passa a criar e executar tarefas **aperiódicas** e **esporádicas**.
- **B1.1** — elas não devem interferir no escalonamento das periódicas; quem as executa é um **servidor** (BS, PS, DS ou SS) escolhido pelo usuário. Os servidores são a Etapa B2.
- **B1.2** — aperiódica = `periodo = 0` no arquivo, e esse valor fica guardado no TCB.
- **B1.3** — esporádica = `periodo < 0`. `|periodo|` é o intervalo mínimo entre duas ocorrências. As ocorrências vêm em `lista_eventos` como `instante01,instante02,...`, cada uma **relativa ao ingresso** (criada em 10, instante 5 ⇒ pronta em 15). Ao ler a linha, é preciso **verificar o tempo mínimo** entre ocorrências consecutivas.

**Respostas do professor que mudam o B1** (resposta do professor no canal da turma, 26/11/2026):
- "Se não tiver nenhum servidor, as tarefas aperiódicas concorrem com as periódicas diretamente."
- "Se o BS foi definido no caso de teste sim, senão, as aperiódicas concorrem diretamente com a CPU pelas tarefas periódicas."
- Sobre a §2.8.2 do capítulo: na fila de aperiódicas, a ordem é FIFO para quem não tem prazo e por prazo absoluto (EDF) para quem tem.

Consequência: há **dois modos**, escolhidos pela presença de um servidor no arquivo (função `hasServer`). A tabela resume:

| Situação | Onde a aperiódica/esporádica espera | Quem a executa |
|---|---|---|
| Nenhuma tarefa `BSxx/PSxx/DSxx/SSxx` | fila de prontos **comum** (`readyQueue`) | o escalonador atual (RM/EDF), como qualquer tarefa |
| Há pelo menos um servidor | **fila de aperiódicas** (`aperiodicQueue`) | os servidores, **na Etapa B2**; no B1 ela espera sem executar |

Uma mudança em relação ao A: no Projeto A, `periodo < 0` era **erro** do arquivo (resposta Q10: "no A é erro, no B tem suas particularidades"). No B, o mesmo valor indica uma esporádica. Os testes do parser que esperavam erro foram revistos no commit `9df4b25`.

### 2. O que foi feito (arquivos e funções)

| Arquivo | O que mudou |
|---|---|
| `simulador/Model.h` | `Task::sporadicOffsets` (instantes da esporádica, vetor sem limite, A3.3.5); `SystemSnapshot::aperiodicQueue`; `NO_DEADLINE`; funções `isAperiodicKind`, `activationLimit`, `firstRelease`, `serverTypeFromId`, `hasServer`, `usesAperiodicQueue`; `isCandidate(t, serverPresent)` |
| `simulador/Parser.h/.cpp` | período com sinal (faixa −10⁹..10⁹); `parseSporadicInstants` (lista, ordem, intervalo mínimo); aperiódica simulada; prazo padrão da esporádica; servidor reconhecido pelo id; avisos novos (`SporadicEmpty`, `SporadicUnsorted`, `SporadicDefaultDeadline`, `ServerPending`, `AperiodicDirect`, `AperiodicWaitServer`) e erros novos (`SporadicInvalidInstant`, `SporadicMinInterval`); `NegativePeriod` saiu |
| `simulador/Scheduler.cpp` | `rmKey`: chave RM da aperiódica/esporádica (**Q-B4**); `candidates` calcula `hasServer` uma vez por instante |
| `simulador/Simulator.h/.cpp` | `baseState` usa `firstRelease`; `releaseActivations` libera os três tipos (`nextReleaseAfter`) e define o prazo absoluto (ou `NO_DEADLINE`); `finishActivations` termina pelo `activationLimit`; `dispatch` monta as duas filas (`releasedBefore`, `aperiodicQueueBefore`); `stalled`/`waitsIndefinitely` e a mensagem de `runToEnd`; edições `ActivateNow`, `SetPeriod`, `SetArrival`, `AddTask` |
| `simulador/MainWindow.cpp`, `Dialogs.h`, `GanttRenderer.cpp` | fila de aperiódicas no painel de estado; "sem prazo" no lugar do número gigante; "Ativar agora" só para periódicas; Nova tarefa aceita período negativo e mostra a dica da lista; Editar tarefa não muda o período da aperiódica |
| `simulador/tests.cpp` | `testParserSporadic`, `testAperiodicEngine`, `testAperiodicEdits`, `testAperiodicFuzz`; invariantes 11 e 12; P12/P13/P14 revistos |

Nenhum arquivo novo em `simulador/` (continua com 18).

### 3. Como funciona, passo a passo
1. **Leitura (parser).** O sinal do período decide o tipo: `> 0` periódica, `0` aperiódica, `< 0` esporádica. Na esporádica, `lista_eventos` é quebrada por vírgula em `sporadicOffsets`, ordenada (com aviso, se veio fora de ordem) e verificada: se dois instantes consecutivos estão a menos de `|periodo|`, é **erro** com linha, tarefa, os dois instantes, a distância e o mínimo. Um id `BS01` com período > 0 recebe `server = BS`. No fim, um aviso diz para onde vão as aperiódicas.
2. **Liberação (motor, `releaseActivations`).** Cada tarefa tem `activationLimit`: 10 (periódica), 1 (aperiódica), nº de instantes (esporádica). A aperiódica é liberada no ingresso; a esporádica em `ingresso + instante_k`. Cada liberação cria um `Job` e uma ocorrência `Arrival` (ícone de chegada, Q5). Prazo absoluto = liberação + prazo, ou `NO_DEADLINE` na aperiódica sem prazo.
3. **Disputa da CPU.**
   - *Sem servidor:* a tarefa é candidata (`isCandidate`) e entra no RM/EDF com o desempate do A4.3. No EDF a chave é o prazo absoluto. No RM a chave é o **prazo relativo**, e sem prazo ela tem a menor prioridade (Q-B4).
   - *Com servidor:* `isCandidate` devolve falso; a tarefa fica na `aperiodicQueue`, ordenada por prazo absoluto e, sem prazo, por ordem de chegada.
4. **Fim.** Concluída a última ocorrência: `Termination` + `TaskFinished`. A simulação acaba quando todas terminam. Com servidor, as aperiódicas nunca terminam no B1, então `stalled` detecta "só restam tarefas esperando servidor" e `runToEnd` para com uma mensagem clara, sem travar.

**Exemplo tick a tick (cenário B1-1, sem servidor).** `RM;2;1`, T1 periódica (ingresso 0, duração 2, período 5, prazo 5) e A aperiódica (ingresso 0, duração 4, sem prazo). Chaves RM: T1 = 5, A = `NO_DEADLINE` (a menor prioridade).

| Instante | O que acontece | CPU1 em [t, t+1) | Fila de prontos |
|---|---|---|---|
| 0 | T1 e A chegam (`Arrival`); T1 tem a menor chave | T1 | A |
| 1 | T1 continua (resta 1) | T1 | A |
| 2 | T1 conclui (`Termination`) e fica dormente; A sobe | A | — |
| 3 | A continua (resta 2) | A | — |
| 4 | A continua (resta 1) | A | — |
| 5 | T1 chega de novo (prazo 10) e **preempta A** (`Preemption`) | T1 | A |
| 6 | T1 continua | T1 | A |
| 7 | T1 conclui; A volta | A | — |
| 8 | A conclui (`Termination` + `TaskFinished`); a CPU desliga | — | — |
| 10 | T1 chega… até a 10ª ocorrência, que termina em 47 | T1 | — |

O mesmo arquivo com uma linha `BS01;…;0;1;4;4` a mais muda tudo: A vai para a `aperiodicQueue` em 0 e **nunca executa** no B1. As periódicas ficam idênticas às do sistema sem A (cenário B1-5 e fuzz).

### 4. Decisões e justificativas (D31–D38)
- **D31 — Esporádica no parser.** Lista separada por vírgula, instantes inteiros de 0 a 10⁹, itens vazios ignorados. **Fora de ordem: ordena com aviso**, porque "pronta em ingresso + instante" não depende da ordem escrita e um arquivo válido não pode falhar (A3.3.7). **Violação do mínimo: erro** (o B1.3 pede a verificação); diferença exatamente igual ao mínimo é válida. **Lista vazia: carrega, ignorada, com aviso**: sem instantes a tarefa nunca seria ativada, e inventar uma ativação seria pior.
- **D32 — Aperiódica.** Simulada, uma ativação no ingresso. **Prazo 0 = sem prazo** (`NO_DEADLINE`, nunca perde). É diferente do D8 das periódicas (prazo 0 = período): a aperiódica não tem período, e trocar pela duração criaria perdas de prazo falsas.
- **D33 — Esporádica no motor.** Uma ocorrência por instante; prazo vazio = `|periodo|`, que faz o papel do período no D8.
- **D34 — Fila de aperiódicas.** Só existe com servidor. A ordem segue a resposta sobre a §2.8.2: com prazo, por prazo absoluto (EDF); sem prazo, FIFO. Uma chave só, `(prazo absoluto, liberação, índice)`, cobre os dois casos, porque as sem prazo valem `NO_DEADLINE`. A fila é recalculada a cada instante, como a fila de prontos, então volta junto ao retroceder.
- **D35 — Sem servidor: concorrem direto.** Segue a resposta do professor de 26/11/2026. No RM, a chave é o prazo relativo (é o que o "deadline monotonic" faria) e sem prazo vale a menor prioridade: **Q-B4**, isolada em `rmKey` (`Scheduler.cpp`). Antes da resposta, a equipe tinha planejado um "Background implícito", que foi **descartado**.
- **D36 — Edição.** `AddTask` aceita aperiódica e esporádica, validadas pelo próprio parser (inclusive o intervalo mínimo). `ActivateNow` e `SetPeriod` são recusados nelas: antecipar uma esporádica poderia violar o mínimo, e mudar o período mudaria o tipo. `SetArrival` desloca os instantes da esporádica, porque eles são relativos ao ingresso.
- **D37 — Servidor reconhecido pelo id já no B1.** O id deve ser `BS/PS/DS/SS` + número, sem diferenciar maiúsculas, e a tarefa precisa ter período > 0. A regra do professor depende de "haver servidor", então a detecção precisa existir já. A política (orçamento, reposição) é do B2; até lá o servidor executa como periódica comum, como na Q12.
- **D38 — Parada sem travar.** `stalled` também conta a aperiódica parada na fila de aperiódicas, com todas as ativações feitas e sem prazo a registrar. A mensagem separa "suspensas" de "esperando servidor (Etapa B2)".

### 5. Perguntas em aberto
- **Q-B4** (nova, em `enunciado.md` §5): sem servidor, qual a prioridade **RM** de uma aperiódica/esporádica? Padrão: prazo relativo; sem prazo, a menor prioridade. Ponto único: `rmKey` em `Scheduler.cpp`.
- **Q-B1** (já existia): eventos de `lista_eventos` além dos instantes da esporádica (mutex, E/S). Hoje o texto é só guardado, com aviso.
- **Q-B3** (já existia): o B1.1 diz "periódicas ou esporádicas"; assumimos "aperiódicas ou esporádicas".
- **Para o B2 decidir:** os servidores são periódicos e, pelo A4.4, terminam após 10 ocorrências. Se ainda houver aperiódicas na fila depois disso, elas ficam sem atendimento. Hoje o `stalled` para a simulação com mensagem.

### 6. Testes adicionados (`simulador/tests.cpp`)
- **Parser** (`testParserSporadic`): aperiódica sem prazo; esporádica válida (`10;1;-5;;0,5,12` ⇒ prazo 5, prontas em 10, 15 e 22); exemplo literal "criada em 10, instante 5 ⇒ 15"; espaços e vírgula final; mínimo exato válido; violação do mínimo (mensagem com instantes, distância e mínimo; duas violações ⇒ dois erros; instante repetido); fora de ordem ordenado com aviso; instante inválido (`x`, `-1`, `0;5`); avisos "concorrem" e "fila de aperiódicas"; `serverTypeFromId`.
- **Revistos:** P12 (`-5` deixou de ser erro), P13 (aperiódica simulada, `BS01` servidor), P14 (ida e volta com aperiódica e esporádica), robustez (só ignoradas / só aperiódicas).
- **Motor** (`testAperiodicEngine`, calculados à mão, tabela em `docs/testes.md` §7b): B1-1 (RM, sem prazo, menor prioridade e preempção), B1-2 (RM, prazo como chave: a aperiódica preempta a periódica), B1-3 (EDF sem prazo), B1-4 (esporádica relativa ao ingresso), B1-5 (com servidor: fila de aperiódicas, ordem EDF/FIFO, perda de prazo na fila, não interferência, parada por `stalled`), B1-6 (2 CPUs).
- **Edição/histórico** (`testAperiodicEdits`): `AddTask` de aperiódica e de esporádica (grade calculada), recusas de `SetPeriod`, `ActivateNow` e do intervalo mínimo, `SetArrival` da esporádica, aperiódica suspensa (`runToEnd` para), retroceder/avançar com os campos novos.
- **Invariantes 11 e 12** (filas coerentes; com servidor, a aperiódica nunca executa sozinha) e **fuzz B1** com 1000 sistemas, com e sem servidor.
- Resultado: **3691 checks, 0 falhas**, build sem warnings. O fuzz das periódicas do A continua com os mesmos 2 521 366 snapshots: nada mudou para quem só tem periódicas.

### 7. Como explicar na defesa
1. **"Como o simulador sabe que uma tarefa é esporádica, e onde fica o intervalo mínimo?"** Pelo sinal do período (`periodo < 0`, B1.3). O valor fica no TCB com o sinal, e `|periodo|` é o mínimo. Os instantes ficam em `Task::sporadicOffsets`, relativos ao ingresso: o primeiro fica pronto em `ingresso + instante` (`firstRelease`).
2. **"E se a lista violar o intervalo mínimo?"** É erro na leitura, com linha, tarefa, os dois instantes, a distância e o mínimo (`parseSporadicInstants`). Fora de ordem não é erro: ordenamos e avisamos, porque o significado não muda (D31).
3. **"As aperiódicas interferem nas periódicas?"** Depende de haver servidor, conforme a resposta do professor de 26/11/2026. Sem servidor, elas concorrem direto, como ele mandou. Com servidor, elas vão para uma fila separada, `aperiodicQueue`, e as periódicas ficam idênticas. Isso é provado pelo cenário B1-5 e pelo fuzz, que compara com o sistema sem aperiódicas.
4. **"No RM, qual a prioridade de uma aperiódica, se ela não tem período?"** Pergunta em aberto Q-B4. Adotamos o prazo relativo, como no deadline monotonic, e sem prazo ela tem a menor prioridade. Está num único ponto, `rmKey`, e trocar a regra é mudar uma linha.
5. **"Por que a simulação não trava se as aperiódicas esperam um servidor que ainda não existe?"** Porque o `stalled` reconhece esse caso (D38), e o `runToEnd` para com uma mensagem dizendo quem ficou esperando e por quê. *(No B2 os servidores passaram a executar; o `stalled` agora cobre o servidor suspenso com aperiódica presa, D48.)*

---

## Etapa B2 — Servidores (BS, PS, DS, SS)

### 1. O que o enunciado pede
- **B1.1** — as aperiódicas/esporádicas são executadas por **um dos servidores** do capítulo, escolhido pelo usuário.
- **B2** — o usuário declara servidores como tarefas periódicas; o tipo vem do prefixo do id (`BSxx`, `PSxx`, `DSxx`, `SSxx`; maiúsculas e minúsculas tanto faz).
- **B2.1** — os outros campos da linha mantêm o significado e definem o comportamento do servidor, conforme o §2.8 do capítulo.
- **B2.2** — todos os servidores usam a **mesma fila** de aperiódicas prontas; a tarefa que um servidor retira sai da fila e os outros não a veem mais.

**Respostas do professor usadas** (`docs/respostas-professor-b.md`):
- **R2** — sem servidor, a aperiódica concorre direto (já era o B1).
- **R3** — BS exatamente como no capítulo: não tem capacidade e só executa quando nenhuma periódica quer a CPU.
- **R4** — no EDF o servidor é uma periódica comum: prazo absoluto = ativação + prazo.
- **R5** — a aperiódica retirada fica **presa** ao servidor até terminar.
- **R6** — ordem da fila: por prazo absoluto quem tem prazo, FIFO quem não tem.
- **R7/R8** — a capacidade é **global**: um servidor com capacidade c e k aperiódicas usa até min(k, c) CPUs ao mesmo tempo, e cada CPU gasta 1 por tick. Vale para PS, DS e SS (Q-B6, decidida pela equipe).
- **R9** — SS: o intervalo ativo começa quando há pedido **e** capacidade, e a reposição é em início + T_s.

### 2. O que foi feito (arquivos e funções)
- `Model.h` — campos novos no TCB: `serverBudget` (capacidade restante), `servedBy` (índice do servidor que prendeu a aperiódica), `ssIntervalStart`, `ssConsumed`, `ssReplenishments` (SS). Funções `isServer`, `usesBudget`, `initialBudget`; `hasServer` ignora servidor terminado; `isCandidate` exclui o BS.
- `Simulator.cpp` — seção "Servidores (Etapa B2)": `updateServers` (capacidade, reposição, intervalo do SS, chegada e fim do BS), `serverWork` (fila de um servidor em ordem R6), `serverCanFinish` (Q-B9), `releaseHeldAperiodics`. `releaseActivations` reativa PS/DS/SS; `chooseTasks` expande o servidor em aperiódicas (struct `Slot`); `dispatch` faz a retirada exclusiva; `runOneTick` gasta a capacidade; `stalled` foi generalizado; recusas de edição.
- `Parser.cpp` — o aviso diz como os campos do servidor foram lidos ("capacidade 2 (campo duracao) e período 10"); no BS avisa que eles não limitam nada.
- `GanttRenderer.cpp` / `MainWindow.cpp` — sem telas nem colunas novas: a dica do Gantt e as colunas que já existiam ("Restante", "Observação", CPU) passam a mostrar "capacidade X de C" e "atendida pelo servidor X".

### 3. Como funciona, passo a passo
Ordem do instante (design §6): conclusões → ativações → **servidores** → perdas de prazo → escalonador → escolha → despacho.

1. **Representação (D39).** A CPU executa a **própria aperiódica** (`cpus[c].taskIndex` = aperiódica) e a aperiódica guarda quem a atende (`servedBy`). O servidor fica `Running` **sem CPU própria** (`cpu = -1`) enquanto alguma aperiódica dele executa. Assim, por CPU e por tick, o snapshot diz "o servidor X executa a aperiódica Y".
2. **Escalonador sem mudança (A4.2).** RM/EDF ordenam o servidor como uma periódica comum (pelo período ou pelo prazo da ativação). Quem "abre" o servidor em aperiódicas é o mecanismo (`chooseTasks`): na vez dele, ocupa até min(k, c) CPUs.
3. **Retirada exclusiva (D41).** A aperiódica livre é retirada no despacho pelo servidor que chega primeiro na ordem do escalonador; a partir daí `servedBy` fica preenchido, ela sai da `aperiodicQueue` e só esse servidor a executa, mesmo que fique sem capacidade (R5).
4. **Estados do servidor (D46).** `Ready` = tem capacidade e trabalho mas ficou sem CPU; `Running` = executa por pelo menos uma aperiódica; `Dormant` = sem trabalho ou sem capacidade. O servidor não perde prazo: o prazo só ordena o EDF.
5. **Política de cada tipo** (em `updateServers`):

| Tipo | Na ativação (a cada T) | Durante o período |
|---|---|---|
| BS | não tem ativações nem capacidade | usa só as CPUs que sobraram, uma aperiódica por CPU (Q-B10) |
| PS | capacidade = C | sem pedido pendente, a capacidade vai a 0 (na ativação ou quando a fila esvazia) |
| DS | capacidade = C (não acumula) | preservada; atende na hora em que a aperiódica chega |
| SS | não repõe nada | intervalo abre com pedido e capacidade, fecha sem pedido ou sem capacidade; repõe o consumido em início + T |

#### BS — Fig. 2.14 (`A(4,10)`, `B(8,20)`, C chega em 5, D em 12, duração 1)
| t | 0–3 | 4–9 | 10–13 | 14–15 | 16 | 17 | 18 |
|---|---|---|---|---|---|---|---|
| CPU | A | B | A | B | C (BS) | D (BS) | — |
| fila | — | C desde 5 | C, D desde 12 | C, D | D | — | BS termina |

C responde em 12 e D em 6; A e B são idênticas ao sistema sem servidor.

#### PS — Fig. 2.15 ×2 (`PS(C=2,T=10)`, `A(8,20)`, `B(16,40)`, C chega em 10 com 2, D em 24 com 1)
| t | 0 | 8 | 10 | 11 | 12 | 20 | 24 | 30 | 31 |
|---|---|---|---|---|---|---|---|---|---|
| executa | A | B | C | C | B | A | A | D | B |
| capacidade | 0 (sem pedido) | 0 | 2 | 1 | 0 | 0 (sem pedido) | 0 (D espera) | 2 | 0 (fila vazia: perde 1) |

D responde em 7: chega quando o PS já entregou a capacidade.

#### DS — Fig. 2.16 ×2 (mesmo sistema com DS)
| t | 0 | 9 | 10 | 11 | 12 | 20 | 24 | 25 | 30 |
|---|---|---|---|---|---|---|---|---|---|
| executa | A | B | C | C | B | A | D (preempta A) | A | B |
| capacidade | 2 | 2 (preservada) | 2 | 1 | 0 | 2 | 2 | 1 | 2 (não 3) |

D responde em 1.

#### SS — Fig. 2.17 ×2 (`A(2,10)` > `SS(C=5,T=20)` > `B(12,28)`, C chega em 9 com 2, D em 16 com 2)
| t | 9 | 10–11 | 12 | 13 | 16–17 | 18 | 29 | 36 |
|---|---|---|---|---|---|---|---|---|
| executa | C | A (preempta C) | C | B | D | B | — | — |
| capacidade | 5 | 4 | 4 | 3 | 3, 2 | 1 | 3 (+2) | 5 (+2) |
| intervalo / reposições | abre em 9 | continua aberto | — | fecha: (29, 2) | abre em 16 | fecha: (36, 2) | aplicada | aplicada |

#### Exemplo do professor (`RM;1;2`, `SS01(C=5,T=10)`, A1 e A2 chegam em 5 com duração 3)
| t | 5 | 6 | 7 | 8 | 15 | 16 |
|---|---|---|---|---|---|---|
| CPU1 / CPU2 | A1 / A2 | A1 / A2 | A1 / — | — | — / A2 | — |
| capacidade | 5 | 3 | 1 (só uma CPU) | 0: fecha, (15, 5) | 5 | 4: fecha, (25, 1) |

Em 7, A2 perde a CPU ("espera o servidor SS01") mas continua presa ao SS (R5); termina em 16.

### 4. Decisões e justificativas (D39–D48)
- **D39** — a CPU executa a aperiódica e o servidor fica `Running` sem CPU: com capacidade global, um servidor pode estar em várias CPUs, e `Task.cpu` só guarda uma.
- **D40** — min(k, c) CPUs por servidor, feito no mecanismo (`chooseTasks`), não na política: RM e EDF ficam iguais (A4.2).
- **D41** — a retirada acontece no despacho, pela ordem do escalonador (BS por último): retirar na chegada deixaria um servidor sem capacidade prender uma aperiódica que outro atenderia já.
- **D42** — BS sem capacidade nem ativações; ignora duração/período/prazo com aviso (R3).
- **D43** — PS perde a capacidade sempre que não há pedido, verificado depois das chegadas do instante (Fig. 2.15).
- **D44** — DS volta ao máximo a cada período, sem acumular (Fig. 2.16).
- **D45** — SS pela R9; no instante: fecha o intervalo → aplica reposições → abre; reposição limitada a C.
- **D46** — PS/DS/SS: cada ativação substitui a anterior, gera `Arrival` (reposição) e nunca gera perda de prazo.
- **D47** — fim do servidor (Q-B9) num ponto só, `serverCanFinish`; `hasServer` ignora servidor terminado (R2).
- **D48** — edições sem sentido recusadas com o motivo (`SetRemaining`/`ActivateNow` em servidor; `SetDuration`/`SetPeriod`/`SetDeadline` no BS); remover um servidor solta as aperiódicas presas; `stalled` reconhece servidor suspenso.

### 5. Perguntas em aberto
- **Q-B9** — quando o servidor termina? Padrão: ≥ 10 ativações e nenhuma aperiódica pendente ou futura (`// PERGUNTA EM ABERTO Q-B9` em `serverCanFinish`).
- **Q-B10** — BS com várias CPUs: uma aperiódica por CPU que sobrou.
- **Q-B7** — capacidade fracionária: com tempo inteiro, num tick executam só tantas aperiódicas quanto a capacidade permite (R8).
- **Q-B1** — mutex, inversão de prioridade, impasse e E/S: **decidido pela equipe (02/12/2026) não implementar**, porque nenhum requisito do B os detalha nem define formato; confirmar com o professor. Os campos-gancho do `Model.h` ficam.

### 6. Testes adicionados (`simulador/tests.cpp`)
- `testServerEngine` — B2-1 a B2-7: BS (Fig. 2.14), PS, DS e SS (versões ×2 do capítulo), o exemplo do professor, a retirada exclusiva com DS01/DS02 (A presa ao DS01 mesmo com o DS02 livre) e o servidor no EDF (R4). Conferem grade, capacidade por instante, reposições do SS, preempções e términos.
- `testServerEdits` — recusas com motivo, mudança de capacidade, remoção de servidor (a aperiódica volta a concorrer direto), servidor criado durante a simulação, servidor suspenso (`stalled`) e ida e volta no histórico.
- `testServerFuzz` — 1000 sistemas aleatórios com 1–3 servidores de tipos sorteados: invariantes 1–14 (capacidade em [0, C], ninguém em duas CPUs, aperiódica só executa dentro de servidor), tudo termina, conservação do SS e determinismo.
- Revisados: P13 (avisos), B1-5 (o BS agora executa A e E) e o fuzz B1. Detalhes em `docs/testes.md` §7c.

### 7. Como explicar na defesa
1. **"Onde está o servidor no Gantt e no estado?"** A CPU mostra a aperiódica que executa (`cpus[c].taskIndex`) e a aperiódica diz qual servidor a atende (`servedBy`). O servidor fica `Running` sem CPU própria porque, com a capacidade global (R7), ele pode estar em duas CPUs ao mesmo tempo.
2. **"O RM e o EDF mudaram para entender servidores?"** Não. Para eles o servidor é uma periódica comum (R4). Quem transforma o servidor em aperiódicas é o `chooseTasks`, no motor: na vez dele ocupa até min(k, c) CPUs. Isso mantém a separação política × mecanismo do A4.2.
3. **"Como dois servidores não pegam a mesma aperiódica?"** Retirada exclusiva no despacho: o primeiro servidor na ordem de prioridade preenche `servedBy`; a aperiódica sai da fila e os outros não a veem (B2.2, R5). O cenário B2-6 prova: A continua presa ao DS01 mesmo com o DS02 com capacidade livre.
4. **"Qual a diferença entre PS e DS?"** O PS entrega a capacidade quando não tem pedido; o DS a guarda até o fim do período. No mesmo sistema, a aperiódica D responde em 7 no PS e em 1 no DS (B2-2 × B2-3).
5. **"Como o SS sabe quando repor?"** Pela R9: o intervalo abre quando há pedido e capacidade, fecha quando acaba um dos dois, e o consumido volta em início + T. No exemplo do professor: abre em 5, fecha em 8 com 5 consumidos, repõe 5 em 15.
6. **"E o BS, com várias CPUs?"** Ele não é candidato do escalonador: depois que todas as candidatas pegaram CPU, o BS ocupa as que sobraram, uma aperiódica por CPU (Q-B10). Por isso as periódicas ficam idênticas ao sistema sem BS (B2-1 e fuzz).
7. **"Quando o servidor termina?"** Pergunta em aberto Q-B9: depois de 10 ativações e sem aperiódica pendente ou futura. Está num único ponto, `serverCanFinish`.
8. **"E mutex, inversão de prioridade e impasse?"** Decidimos não implementar (Q-B1): nenhum requisito do B os detalha nem define formato no arquivo. Os ganchos do modelo continuam lá, e vamos confirmar com o professor.

---

## Etapa B4 — Visualização de servidores e aperiódicas no Gantt

### 1. O que o enunciado pede
- **B4** — o Gantt deve mostrar **claramente** quando o **servidor** está executando e quando a **aperiódica/esporádica** está executando. O enunciado sugere "um padrão de preenchimento diferente de sólido, ou uma borda diferente em espessura ou padrão de desenho".
- **RG3** — cada elemento gráfico precisa de uma entrada na **legenda**, e deve ficar claro **em qual processador** cada tarefa executa.
- **A2.1** continua valendo: executando = cor da tarefa; pronta = ausência de cor; suspensa = preto com outro preenchimento (pontos). **A2.4**: a imagem exportada sai do mesmo desenho da tela. **A2.5**: eixo Y decrescente por id. **Q5**: setas de chegada e de término a cada ativação.

O que o B2 deixou pronto no estado (D39): a CPU executa a **própria aperiódica** (`cpus[c].taskIndex`), a aperiódica guarda o servidor que a atende (`servedBy`) e o servidor fica `Running` **sem CPU própria** (`cpu = -1`). Com a capacidade global (R7), um servidor pode atender várias aperiódicas em CPUs diferentes ao mesmo tempo. O B4 só precisou **desenhar** esse estado; o motor não mudou.

### 2. O que foi feito (arquivos e funções)

| Arquivo | O que mudou |
|---|---|
| `simulador/Model.h` | `enum class GanttCell` e `ganttCellOf(const Task&)`: a regra "estado → estilo" de cada célula, sem Qt (D63). Substituem o `Cell`/`cellOf` que eram locais do renderizador |
| `simulador/GanttRenderer.cpp` | `drawBar` desenha os dois estilos novos; `drawHatch` ganhou cor, espessura, espaçamento e sentido (`mirrored`); `labelFits`; o painel de CPUs mostra "A1 (SS01)" e começa um trecho novo quando o servidor muda; `legendItems`/`paintLegend` têm duas entradas novas |
| `simulador/GanttRenderer.h` | cabeçalho: B4 e D59–D64 |
| `simulador/tests.cpp` | `testGanttCells` (20 checks) |

Nenhum arquivo novo em `simulador/`, nenhuma tela nova, nenhuma opção nova. A tela, o PNG e o SVG usam as mesmas `paint`/`paintLegend`.

### 3. Tabela "estado → estilo de desenho" (visão completa, A + B)

| Situação | `GanttCell` | Desenho | Origem |
|---|---|---|---|
| periódica executando | `Running` | cor sólida, contorno fino preto, `CPUk` dentro | A2.1, D2 |
| **servidor executando** (atende ≥ 1 aperiódica) | `ServerRunning` | branco com **hachura "\" na cor do servidor**, contorno preto, sem `CPUk` | B4, D59 |
| **aperiódica/esporádica executando** (com ou sem servidor) | `AperiodicRunning` | cor sólida, **borda grossa tracejada preta e branca**, `CPUk` dentro | B4, D60 |
| pronta (qualquer tipo, inclusive o servidor com trabalho e sem CPU e a aperiódica presa a um servidor sem capacidade) | `Ready` | retângulo branco com contorno | A2.1, D61 |
| suspensa (qualquer tipo) | `Suspended` | preto pontilhado | A2.1, D61 |
| ainda não chegou, dormente, terminada | `None` | nada | D2 |
| CPU desligada (painel de CPUs) | — | hachura "/" cinza fina, contorno cinza | A1.2, D11 |
| CPU executando periódica (painel de CPUs) | — | cor sólida + id | RG3 |
| CPU executando aperiódica (painel de CPUs) | — | estilo da aperiódica + **"A1 (SS01)"** se couber; senão "A1" | RG3, D62 |

Os ícones (chegada, término, perda de prazo, preempção, migração, sorteio, CPU liga/desliga, edição) e o destaque do instante atual **não mudaram**.

### 4. Como ler um Gantt com servidor (exemplo do professor, cenário B2-5)
`RM;1;2`, `SS01` (C = 5, T = 10), `A1` e `A2` aperiódicas que chegam em 5 com duração 3. Uma coluna por instante [k, k+1):

| Linha | 5 | 6 | 7 | 8–14 | 15 | 16 |
|---|---|---|---|---|---|---|
| `SS01` | hachura | hachura | hachura | nada (dormente, sem capacidade) | hachura | nada |
| `A2` | cor + tracejado, `CPU2` | cor + tracejado, `CPU2` | branco (pronta, presa ao SS) | branco | cor + tracejado, `CPU2` | seta ↓ (terminou) |
| `A1` | cor + tracejado, `CPU1` | cor + tracejado, `CPU1` | cor + tracejado, `CPU1` | seta ↓ em 8 (terminou) | | |
| CPU1 | `A1 (SS01)` | `A1 (SS01)` | `A1 (SS01)` | desligada | desligada | desligada |
| CPU2 | `A2 (SS01)` | `A2 (SS01)` | desligada | desligada | `A2 (SS01)` | desligada |

Leitura: em 5 e 6 a **mesma** hachura do SS01 coincide com **duas** aperiódicas tracejadas, uma em cada CPU: é a capacidade global (R7). Em 7 sobra capacidade 1 e só A1 continua; A2 fica branca (pronta), presa ao SS (R5). De 8 a 14 a linha do SS fica vazia, porque ele está sem capacidade. Em 15 a reposição chega e a hachura volta junto com A2. As setas ↑ verdes marcam a chegada de A1 e A2 em 5 e cada ativação do SS; as setas ↓ azuis, o fim de cada aperiódica. Na dica do mouse (tooltip), a linha do SS mostra "executando aperiódicas" e a capacidade restante; a da aperiódica mostra "atendida pelo servidor SS01".

Imagens geradas na verificação (fora do Git, padrão `gantt_*.png/svg`): um arquivo com PS01 e SS01 atendendo aperiódicas em 2 CPUs (em 9 os dois servidores executam ao mesmo tempo) e o `caso-teste-rt-b-exemplo.txt` (sS1 e Ps02, 1 CPU).

### 5. Decisões e justificativas (D59–D64)
- **D59 — Servidor executando = hachura "\" na cor dele, sem `CPUk`.** É a 1ª sugestão do B4 (preenchimento não sólido). A cor continua a do servidor (A2.1). O sentido "\", a cor e as linhas grossas o separam da CPU desligada ("/" cinza fina). Não há `CPUk` porque o servidor não tem CPU própria e pode estar em várias ao mesmo tempo (R7): a CPU aparece na linha de cada aperiódica.
- **D60 — Aperiódica/esporádica executando = cor sólida + borda grossa tracejada + `CPUk`, com ou sem servidor.** É a 2ª sugestão do B4 (borda diferente). O preenchimento sólido mantém o A2.1 e não se confunde com a suspensa (pontos pretos) nem com o servidor (hachura). O B4 fala de "aperiódicas/esporádicas executando" sem depender de servidor; um estilo que depende só do tipo da tarefa é a regra mais simples de ler. Os traços pretos vão sobre uma borda branca: numa cor escura, um traço preto sozinho sumiria (conferido no exemplo do professor, com `A01` azul-escuro).
- **D61 — Pronta, suspensa e "nada" iguais ao A para todos os tipos.** O B4 só pede distinguir a execução. Um segundo desenho para "pronta" daria dois significados ao mesmo estado.
- **D62 — Painel de CPUs: estilo da aperiódica + "A1 (SS01)".** O RG3 exige saber o que cada CPU executa. O nome do servidor reaproveita o rótulo existente; se não couber, fica só "A1", e o servidor se vê pela hachura no mesmo instante.
- **D63 — Regra em `ganttCellOf` (Model.h), testada sem Qt.** O `sim_tests` não liga no Qt; com a regra no núcleo, "quem recebe qual desenho" é testado sem criar teste de imagem.
- **D64 — Legenda com as duas entradas novas, sempre presentes.** Uma só legenda (`paintLegend`) serve à tela, ao PNG e ao SVG (RG3, A2.4).

### 6. Perguntas em aberto (a confirmar com o professor; numerar ao integrar, para não colidir com as do B3)
- A execução de uma aperiódica servida aparece em **duas linhas** ao mesmo tempo (servidor hachurado e aperiódica tracejada). O professor espera isso, ou que ela apareça só na linha do servidor, como "tarefa servidora"? Padrão: nas duas (D59, D60), porque o B4 pede para ver "quando o servidor está executando **e** quando as tarefas aperiódicas/esporádicas estão executando".
- A aperiódica **sem servidor** (concorrendo direto, R1) também usa a borda tracejada? Padrão: sim (D60), porque o estilo depende do tipo da tarefa.
- O estado **suspensa** não pode ser produzido pelo arquivo (Q-B1: sem mutex nem E/S), só por edição manual. O desenho é o do A (pontos pretos), conferido na legenda e no teste de `ganttCellOf`, mas não numa simulação exportada.

### 7. Testes adicionados (`simulador/tests.cpp`)
- `testGanttCells`: no exemplo do professor (B2-5), o SS01 é `ServerRunning` e A1/A2 são `AperiodicRunning` em 5; A2, presa e sem capacidade, é `Ready` em 10; em **todo** instante, um servidor `ServerRunning` tem alguma CPU executando uma aperiódica dele, e uma aperiódica `AperiodicRunning` está numa CPU. No PS (B2-2): periódica `Running`, PS `ServerRunning`, C `AperiodicRunning`, B preemptada `Ready`. Sem servidor (B1-1): a aperiódica é `AperiodicRunning` (D60). TCB montado à mão: suspensa e terminada de qualquer tipo (D61).
- Conferência visual com `sim_gui --exportar` (PNG + SVG): ver `docs/testes.md` §7d.
- Resultado: **6076 checks, 0 falhas** (eram 6056), build sem warnings.

### 8. Como explicar na defesa
1. **"Como eu vejo no Gantt que o servidor está executando?"** Pela hachura "\" na cor dele, na linha do servidor. Ela aparece nos instantes em que ele está `Running`, ou seja, atendendo pelo menos uma aperiódica (D39, D59). A legenda tem a entrada "Servidor executando".
2. **"E a aperiódica? Por que não hachurada também?"** A aperiódica tem a cor sólida dela (A2.1) com borda grossa tracejada (D60). São as duas sugestões do B4, uma para cada: assim, servidor, aperiódica, periódica (sólida, contorno fino) e suspensa (pontos pretos) não se confundem.
3. **"Em qual CPU o servidor está?"** O servidor não tem CPU própria: ele executa por meio das aperiódicas (D39), possivelmente em várias CPUs (R7). Por isso a linha dele não tem `CPUk`; a linha de cada aperiódica tem, e o painel de CPUs mostra "A1 (SS01)" (D62).
4. **"A imagem exportada é igual à tela?"** Sim: `paint` e `paintLegend` desenham na tela, no `QImage` (PNG) e no `QSvgGenerator` (SVG). A hachura e os pontos são desenhados linha a linha, então saem iguais nos dois formatos (A2.4).
5. **"Como vocês testaram um desenho?"** A regra que decide o estilo (`ganttCellOf`) é uma função pura do núcleo, testada no `sim_tests` (`testGanttCells`). O desenho em si foi conferido nas imagens exportadas pelo modo sem janela.
