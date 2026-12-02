# Projeto B — Explicação das etapas (para a defesa)

> Documento vivo: cada etapa do Projeto B acrescenta uma seção. Escrito para um colega de turma que precisa explicar o código oralmente. As decisões citadas (D31…) estão também na tabela do `docs/design.md` §4; os requisitos (B1.x) estão em `docs/enunciado.md`.

## Índice
1. [Etapa B1 — Tarefas aperiódicas e esporádicas](#etapa-b1--tarefas-aperiódicas-e-esporádicas)
2. Etapa B2 — Servidores *(a fazer)*
3. Etapa B3 — Teste de escalonabilidade *(a fazer)*
4. Etapa B4 — Visualização de servidores e aperiódicas *(a fazer)*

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
5. **"Por que a simulação não trava se as aperiódicas esperam um servidor que ainda não existe?"** Porque o `stalled` reconhece esse caso (D38), e o `runToEnd` para com uma mensagem dizendo quem ficou esperando e por quê.
