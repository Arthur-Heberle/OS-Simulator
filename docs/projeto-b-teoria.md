# projeto-b-teoria.md — Teoria do Projeto B (servidores e escalonabilidade)

> Referência para implementar **B2** (servidores BS/PS/DS/SS) e **B3** (teste de escalonabilidade).
> Fonte principal: `docs/2-Sistemas de Tempo Real - Capitulo 2-full.pdf` (o "capítulo"), lido por inteiro.
> Este arquivo **não decide** nada que esteja em `design.md`; as decisões viram `D..` lá. Tudo o que **não está no capítulo** vem marcado como **PROPOSTA (não está no capítulo)**.

> **⚠ ATUALIZAÇÃO (02/12/2026):** o professor respondeu várias das dúvidas deste documento (ver `docs/respostas-professor-b.md`). **Essas respostas vencem as PROPOSTAS daqui.** Em especial:
> - **Sem servidor:** as aperiódicas concorrem direto com as periódicas. **Não há BS implícito** (R1).
> - **Teste com m CPUs:** teto do algoritmo × m (EDF: U ≤ m; RM: U ≤ m·n(2^(1/n)−1)), em vez de GFB ou Bertogna (R10).
> - **Capacidade global:** o servidor pode atender várias aperiódicas em CPUs diferentes ao mesmo tempo, e todas consomem a mesma capacidade. Vale para PS, DS e SS (R7, Q-B6).
> - **Intervalo ativo do SS:** começa quando há pedido pendente e capacidade (R9).

## 0. Convenções deste documento

- **Páginas:** cito o número **impresso no livro** (o capítulo começa na p. 11). A página do PDF é **p. do livro − 10** (ex.: p. 50 do livro = p. 40 do PDF). A seção 2.8 vai da p. 48 à p. 58.
- **Figuras:** o texto do PDF foi extraído com `pdftotext`; os desenhos dos Gantt não aparecem legíveis. As linhas do tempo abaixo foram **reconstituídas a partir do texto e das tabelas do capítulo** e conferidas uma a uma com as frases do texto (instantes citados: 5, 6, 12, 12,5, 14,5, 15, 18…).
- **Notação:** `C_s` = capacidade (orçamento) do servidor = campo `duracao`; `T_s` = período do servidor = campo `periodo`; `U_s = C_s/T_s`. Para tarefa periódica: `C_i`, `P_i` (período), `D_i` (prazo relativo), `U_i = C_i/P_i`.
- **Ticks:** o simulador usa ticks inteiros e o tick `t` é o intervalo `[t, t+1)`. Os exemplos do capítulo usam meias unidades (0,5; 2,5); por isso, cada exemplo vem também numa versão **×2 em ticks inteiros**, pronta para virar cenário dourado em `docs/testes.md`.

---

## 1. Tipos de tarefa (§2.2.1, p. 12–15; §2.8, p. 48–49)

| Tipo | Definição do capítulo | Descrição formal | No arquivo (enunciado) |
|---|---|---|---|
| **Periódica** | "ativações ... numa seqüência infinita, uma só ativação por intervalo regular chamado de Período" (p. 13). Usualmente *hard* (crítica). | Quádrupla `(J_i, C_i, P_i, D_i)`; k-ésima ativação: `d_ik = (k−1)P_i + D_i` (p. 14). | `periodo > 0` |
| **Aperiódica** | "a ativação ... responde a eventos internos ou externos definindo uma característica aleatória nessas ativações" (p. 13). Usualmente *soft*. Aperiódica pura é descrita só por `C_i` e `D_i` (p. 15). | `(C_i, D_i)`; prazo absoluto `d = a + D_i`. | `periodo = 0` (B1.2) |
| **Esporádica** | "subconjunto das tarefas aperiódicas" com "intervalo mínimo conhecido entre duas ativações consecutivas"; por isso pode ser crítica (*hard*) (p. 13). | Tripla `(C_i, D_i, min_i)`; `D_i` medido a partir da chegada da requisição; `d2 = a2 + D_i` (p. 15). | `periodo < 0`, `|periodo| = min_i`, ocorrências em `lista_eventos` (B1.3) |

Outros pontos do capítulo que importam:
- **Aperiódica "firm"** (p. 49): aperiódica com prazo *hard* que precisa de **garantia dinâmica** (teste de aceitação na chegada; se falhar, é descartada). As aperiódicas *soft* e as sem requisito temporal "necessitam apenas de bons tempos de resposta" (p. 49).
- **Carga estática** = periódicas + esporádicas (pior caso conhecido). **Carga dinâmica** = aperiódicas (pico desconhecido) (p. 17).
- Na análise, a esporádica entra como periódica de período `min_i`: `U_i = C_i / min_i` (p. 21) e "podemos interpretar o valor P_i também como o mínimo intervalo entre requisições (min_i)" (p. 27).
- Nos servidores do capítulo, as aperiódicas são "processamentos sem prazos ..., escalonadas segundo abordagens de melhor esforço usando políticas **FIFO**" (§2.8.2, p. 58). Outras ordenações são permitidas, mas o texto não as detalha.

---

## 2. Servidores (§2.8.1, p. 49–57)

### 2.0 O que vale para todos

- O capítulo apresenta os servidores **só para prioridade fixa, especificamente RM** ("As técnicas examinadas nesse item são para políticas baseadas em prioridades fixas, mais precisamente, o Rate Monotonic", p. 49). Os servidores para prioridade dinâmica (EDF) estão no "Anexo A [SpB96]" (p. 49), **que não faz parte do PDF**. Tudo o que este documento diz sobre servidores sob **EDF** é **PROPOSTA**.
- PS, DS e SS são **tarefas periódicas** com período `T_s` e capacidade `C_s`. A prioridade delas é dada pelo **RM**, como a de qualquer periódica (p. 50, 52, 53). O BS não é uma tarefa periódica; ele usa a prioridade mais baixa (p. 49).
- A ordem dentro da fila de aperiódicas é **FIFO** (p. 58).
- O capítulo não cita multiprocessador nos servidores (ver §4 e §5).
- O exemplo-base de BS, PS e DS é o mesmo, tirado de [SSL89]: periódicas **A (C=4, P=10)** e **B (C=8, P=20)**, aperiódica **C** chegando em **t=5** e aperiódica **D** chegando em **t=12**. No BS, `C_C = C_D = 1`; no PS e no DS, `C_C = 1` e `C_D = 0,5`.

### 2.1 Quadro-resumo

| | **BS** Background | **PS** Polling | **DS** Deferrable | **SS** Sporadic |
|---|---|---|---|---|
| Parâmetros | nenhum (só a prioridade mais baixa) | `C_PS`, `P_PS`, prioridade RM | `C_DS`, `P_DS`, prioridade RM | `C_SS`, `P_SS`, prioridade RM (ou DM, p. 57) |
| Consome orçamento | não tem orçamento | enquanto executa aperiódica | enquanto executa aperiódica | enquanto executa aperiódica |
| Reposição: quando | — | a cada ativação (`k·P_PS`) | a cada ativação (`k·P_DS`) | em `RT = início do intervalo ativo em que houve consumo + P_SS` |
| Reposição: quanto | — | volta ao máximo `C_PS` | volta ao máximo `C_DS` (não acumula) | **exatamente o que foi consumido** naquele intervalo |
| Sem aperiódica pronta na ativação | — | **suspende-se e perde a capacidade** até a próxima ativação | **guarda a capacidade** durante todo o período | **guarda a capacidade** (não há ativação periódica de orçamento) |
| Preserva orçamento? | — | **não** | **sim** (dentro do período) | **sim** |
| Entra no teste RM como | não entra | periódica `C_PS/P_PS` | **não** como periódica simples: limite próprio [19] | periódica `C_SS/P_SS` |
| Página | 49–50 | 50–52 | 52–53 | 53–57 |

### 2.2 Background Server (BS) — p. 49–50

**Regra do capítulo:** "atender as requisições aperiódicas quando a fila de prontos envolvendo tarefas periódicas está vazia" (p. 49). As periódicas ficam com as prioridades mais altas (RM) e as aperiódicas com as mais baixas.
- **Parâmetros:** nenhum. O capítulo não dá capacidade nem período ao BS (na tabela da Fig. 2.14 o BS nem aparece como tarefa).
- **Orçamento:** não existe. A aperiódica executa enquanto não houver periódica pronta.
- **Reposição:** não se aplica.
- **Sem aperiódica:** nada acontece.
- **Prioridade:** abaixo de todas as periódicas. Sob EDF (**PROPOSTA**): o mesmo, ou seja, aperiódica só executa se não houver periódica pronta.
- **Comentário do capítulo:** tempos de resposta "muito altos"; só serve quando as aperiódicas não são críticas e a carga periódica não é alta (p. 50).

**Exemplo (Fig. 2.14, p. 50, de [SSL89]):** A(4,10) > B(8,20) pelo RM; C chega em 5 (C=1); D chega em 12 (C=1). A carga periódica tem U = 0,8 ≤ 0,828 (p. 50). Valores inteiros, sem escala:

| Intervalo | CPU | Eventos | Fila de aperiódicas |
|---|---|---|---|
| [0,4) | A | A e B chegam em 0 | — |
| [4,10) | B (6 de 8) | C chega em 5 | C |
| [10,14) | A (2ª ativação) | D chega em 12 | C, D |
| [14,16) | B (8 de 8, termina em 16) | | C, D |
| [16,17) | **C** (resposta 12) | só agora não há periódica pronta | D |
| [17,18) | **D** (resposta 6) | | — |
| [18,20) | ociosa (CPU desligada) | | — |
| 20 | A e B chegam de novo | | |

O capítulo confirma: "As requisições C e D são executadas no fim da escala ..., depois que a carga periódica foi completada" (p. 50). O texto diz "figura 2.16" nesse trecho, mas é a 2.14 (erro de redação do capítulo).

### 2.3 Polling Server (PS) — p. 50–52

**Regras do capítulo:**
- É uma tarefa periódica com período `P_PS` e computação `C_PS`, com prioridade dada pelo RM (p. 50).
- **Consumo:** "Em cada ativação, a tarefa servidora executa as requisições aperiódicas pendentes dentro do limite de sua capacidade C_PS" (p. 50). Com duas aperiódicas na fila, ela atende **as duas em sequência (FIFO)**, enquanto houver capacidade. O que sobrar de uma aperiódica fica para a próxima ativação.
- **Reposição:** no início de cada período, a capacidade é "restaurada no seu máximo" (p. 51). Ela **não acumula**.
- **Sem aperiódica pendente:** "a tarefa PS se suspende até a sua nova chegada, no próximo período. Neste caso, a sua capacidade C_PS é entregue para a execução de tarefas periódicas pendentes. Se um pedido aperiódico ocorre logo depois da suspensão da tarefa servidora, o pedido deve aguardar até o início do próximo período" (p. 50). Isso vale também no meio do período: quando a fila esvazia, a capacidade que sobrou é **perdida** (no exemplo, D consome só 0,5 dos 1,0 disponíveis).
- **Preservação:** não preserva.
- **Ativação simultânea à chegada:** em t=5, "a chegada de uma requisição aperiódica C coincide com a chegada da servidora PS. Com isto, a capacidade C_PS é consumida" (p. 51). Logo, uma aperiódica que chega **no mesmo tick** da ativação **é atendida**. Ordem proposta no tick: primeiro as chegadas, depois a ativação ou reposição, depois a verificação "fila vazia ⇒ capacidade 0".
- **Prioridade:** RM pelo período `P_PS`. Sob EDF (**PROPOSTA**): cada ativação do PS é um job com prazo absoluto `ativação + P_PS` (ou `+ prazo`, ver §5).

**Exemplo do capítulo (Fig. 2.15, p. 51):** PS(C=1, P=5) > A(4,10) > B(8,20) pelo RM; C chega em 5 (C=1); D chega em 12 (C=0,5).
> Atenção: a tabela da Fig. 2.15 lista as prioridades como A=3, B=2, PS=1, o que contradiz o RM para A e B. Pelo RM, e pelo comportamento descrito no texto, a ordem é PS > A > B. Isso parece erro da tabela.

Linha do tempo do capítulo: em 0 não há aperiódica e a capacidade é perdida; A [0,4); B [4,5); em 5, C chega junto com a ativação: **C [5,6)**; B [6,10); em 10 não há aperiódica e a capacidade é perdida; A [10,14); D chega em 12 e **espera**; B [14,15); em 15: **D [15;15,5)**; B [15,5;17,5).

**Versão ×2 em ticks inteiros (cenário dourado sugerido):** PS(C=2, T=10), A(8,20), B(16,40); C chega em 10 (dur. 2); D chega em 24 (dur. 1).

| Intervalo | CPU | Evento | Capacidade do PS |
|---|---|---|---|
| 0 | | ativação do PS, fila vazia ⇒ suspende | 2 → **0** |
| [0,8) | A | | 0 |
| [8,10) | B (2/16) | | 0 |
| 10 | | ativação do PS (cap. 2); C chega no mesmo tick | 2 |
| [10,12) | **PS→C** (C termina em 12; resposta 2) | | 2 → 0 |
| [12,20) | B (10/16) | | 0 |
| 20 | | ativação do PS, fila vazia ⇒ suspende; A chega | **0** |
| [20,28) | A | D chega em 24 e **espera** | 0 |
| [28,30) | B (12/16) | | 0 |
| 30 | | ativação do PS (cap. 2), D pendente | 2 |
| [30,31) | **PS→D** (D termina em 31; resposta 7) | fila esvazia ⇒ sobra perdida | 2 → 1 → **0** |
| [31,35) | B (16/16, termina em 35) | | 0 |
| [35,40) | ociosa | | 0 |

### 2.4 Deferrable Server (DS) — p. 52–53

**Regras do capítulo:**
- É uma tarefa periódica com prioridade dada pelo RM; "usualmente executa na prioridade mais alta do conjunto periódico" (p. 52).
- **Preservação:** "Ao contrário do PS, o DS conserva a sua capacidade ... mesmo quando não existir requisições durante a ativação" (p. 52).
- **Consumo:** "Requisições não periódicas podem ser atendidas no nível de prioridade da tarefa servidora, enquanto a sua capacidade C_DS não se esgotar no período correspondente" (p. 52). Uma aperiódica que chega no meio do período é atendida **na hora** (se a prioridade permitir). Com duas na fila, elas são atendidas em FIFO até a capacidade acabar.
- **Reposição:** "No início de cada período da tarefa servidora, a sua capacidade ... é restaurada" (p. 52), "volta ao seu valor máximo (C_DS=1)" (p. 53). É **reposição ao máximo, não soma**: capacidade que sobrou no fim do período **não passa** para o próximo.
- **Sem aperiódica na ativação:** a capacidade fica guardada "durante todo o período" (p. 52). O DS não ocupa CPU enquanto não há aperiódica.
- **Prioridade:** RM pelo período. Sob EDF (**PROPOSTA**): job com prazo `fim do período corrente` (ver ressalva do teste em §3.6).

**Exemplo do capítulo (Fig. 2.16, p. 52–53):** DS(C=1, P=5), A(4,10), B(8,20), C em 5 (C=1), D em 12 (C=0,5).
> A tabela da Fig. 2.16 repete os dados da 2.15, inclusive o rótulo "tarefa servidora PS" e as prioridades trocadas. Pelo texto, é um DS com prioridade mais alta.

Linha do tempo do capítulo: em 0 a capacidade é preservada; A [0,4); B [4,5); **C [5,6)** (capacidade 0); B [6,10); em 10 a capacidade volta a 1; A [10,12); em 12, D chega e **preempta A**: **D [12;12,5)** (capacidade 0,5); A [12,5;14,5); B [14,5;17,5); em 15 a capacidade volta a 1. A resposta de D cai de 3,5 (PS) para **0,5**.

**Versão ×2:** DS(C=2, T=10), A(8,20), B(16,40); C em 10 (dur. 2); D em 24 (dur. 1).

| Intervalo | CPU | Evento | Capacidade do DS |
|---|---|---|---|
| 0 | | ativação, fila vazia ⇒ **guarda** | 2 |
| [0,8) | A | | 2 |
| [8,10) | B (2/16) | | 2 |
| 10 | | reposição ao máximo (já era 2); C chega | 2 |
| [10,12) | **DS→C** (resposta 2) | | 2 → 0 |
| [12,20) | B (10/16) | | 0 |
| 20 | | reposição; A chega | 2 |
| [20,24) | A (4/8) | | 2 |
| [24,25) | **DS→D** (preempta A; resposta 1) | D chega em 24 | 2 → 1 |
| [25,29) | A (8/8) | | 1 |
| [29,35) | B (16/16) | em 30: reposição ao **máximo** ⇒ 2 (não 3) | 1 → 2 |
| [35,40) | ociosa | | 2 |

**Por que o DS atrapalha a análise** (p. 53): "O comportamento da servidora com a prioridade mais alta, podendo se executar em qualquer ponto do seu período não é captada pelo teste do RM". O pior caso é o **efeito "back-to-back"**: o DS guarda `C_DS` até o fim de um período e logo em seguida gasta mais `C_DS` no início do seguinte, ou seja, `2·C_DS` seguidos. No próprio exemplo acima (U = 0,4 + 0,4 + 0,2 = 1,0), existe um padrão de chegadas em que B perde o prazo: o DS executa 5 unidades dentro de [0,20), e 5 + 8 + 8 = 21 > 20. Os instantes da Fig. 2.16 só não pegam esse pior caso.

### 2.5 Sporadic Server (SS) — p. 53–57

**Termos do capítulo (p. 54):**
- `p_s`: prioridade **em execução** no processador; `p_i`: um nível de prioridade.
- **Intervalo ativo** de `p_i`: enquanto `p_s ≥ p_i`, ou seja, enquanto executa algo de prioridade igual ou maior que a do servidor.
- **Prioridade desativada:** `p_i > p_s`.
- **Tempo de preenchimento `RT_i`:** instante em que se restaura a capacidade consumida durante o intervalo ativo.

**Regras do capítulo:**
- "cria uma tarefa periódica que atua em um só nível de prioridade" (p. 53). A prioridade é dada pelo RM (ou pelo DM, se `D < min`, p. 56–57).
- **Preservação:** "preserva sempre a sua capacidade no nível em que foi projetada" (p. 54). Sem aperiódica, nada é consumido e **nenhuma reposição é agendada**. No exemplo, o primeiro intervalo ativo (execução de A em t=0) "não [tem] consumo de capacidade ... devido a ausência de requisições" (p. 54).
- **Consumo:** enquanto executa aperiódica.
- **Reposição: quando:** `RT = (início do intervalo ativo em que houve o consumo) + P_SS`. O capítulo diz: "adicionando o valor do período da servidora ao tempo de início do intervalo onde p_i era ativo e ocorreu o consumo considerado" (p. 54).
- **Reposição: quanto:** "A quantidade a ser preenchida é igual a capacidade do servidor consumida no intervalo ativo" (p. 54).
- **Preempção por tarefa mais prioritária não divide o intervalo:** "A preempção de C pela tarefa A em t = 5 não define dois intervalos ativos ... porque, entre os tempos t=4,5 e t=6,5, a condição p_SS ≤ p_s se mantém" (p. 55).
- **Análise:** "a servidora SS pode ser substituída no teste do RM ... por uma tarefa periódica com período P_SS e tempo de computação C_SS" (p. 55). Essa é a grande vantagem do SS sobre o DS.

**Exemplo do capítulo (Fig. 2.17, p. 54–55):** A(C=1, P=5) prioridade 1 (a mais alta), **SS(C=2,5, P=10)** prioridade 2, B(C=6, P=14) prioridade 3; C chega em **4,5** (C=1); D chega em **8** (C=1).
Linha do tempo: A [0,1); B [1;4,5); C chega e o SS preempta B: **C [4,5;5)**; em 5, A chega e preempta C: A [5,6); **C [6;6,5)** (C termina); o intervalo ativo começou em 4,5 ⇒ **RT = 14,5, reposição de 1**; B [6,5;8); D chega em 8 e preempta B: **D [8,9)** ⇒ **RT = 18, reposição de 1**; B [9,10) (B termina). Capacidade: 2,5 → 2 (em 5) → 1,5 (em 6,5) → 0,5 (em 9) → 1,5 (em 14,5) → 2,5 (em 18).

**Versão ×2:** A(C=2, T=10) > SS(C=5, T=20) > B(C=12, T=28); C chega em 9 (dur. 2); D chega em 16 (dur. 2).

| Intervalo | CPU | Evento | Cap. SS | Reposições pendentes |
|---|---|---|---|---|
| [0,2) | A | intervalo ativo sem consumo ⇒ nada agendado | 5 | — |
| [2,9) | B (7/12) | | 5 | — |
| [9,10) | **SS→C** | C chega em 9; **início do intervalo ativo = 9** | 5 → 4 | — |
| [10,12) | A | A preempta C; intervalo ativo **continua** | 4 | — |
| [12,13) | **SS→C** (termina em 13; resposta 4) | fila vazia ⇒ fecha intervalo: consumo 2 | 4 → 3 | (29, +2) |
| [13,16) | B (10/12) | | 3 | (29, +2) |
| [16,18) | **SS→D** (resposta 2) | D chega em 16; intervalo inicia em 16; consumo 2 | 3 → 1 | (29, +2), (36, +2) |
| [18,20) | B (12/12) | | 1 | idem |
| [20,22) | A | | 1 | idem |
| [22,28) | ociosa | | 1 | idem |
| 28… | B (2ª ativação), A em 30… | em **29**: +2 ⇒ 3; em **36**: +2 ⇒ 5 | 3 → 5 | — |

**Regras finas do SS para o simulador (PROPOSTA de implementação, fiel nos exemplos):**
1. Estado do SS: `capacidade`, lista de `(instanteRT, quantidade)` pendentes, `inicioIntervalo` (−1 se não há intervalo aberto) e `consumidoNoIntervalo`.
2. No começo do tick `t`, aplicar toda reposição com `instanteRT == t`: `capacidade += quantidade`, limitada a `C_SS`. O limite nunca deveria ser atingido, mas fica como proteção.
3. O intervalo ativo **abre** no primeiro tick em que o SS executa uma aperiódica sem ter intervalo aberto: `inicioIntervalo = t`.
4. O intervalo **fecha** quando o SS fica sem aperiódica pendente ou sem capacidade. Preempção por tarefa mais prioritária **não** fecha o intervalo. Ao fechar, se `consumidoNoIntervalo > 0`, agendar `(inicioIntervalo + T_SS, consumidoNoIntervalo)`.
5. **Diferença em relação ao capítulo:** pelo capítulo, o intervalo ativo começa quando `p_s ≥ p_SS`, o que pode acontecer **antes** do primeiro consumo. Exemplo: uma tarefa mais prioritária já executava quando a aperiódica chegou. Nesse caso o capítulo daria um `RT` **mais cedo**. A regra "início do consumo" dá um RT igual ou mais tarde, portanto é **mais conservadora** (nunca prejudica as periódicas). Ela coincide com os dois exemplos do capítulo (4,5 e 8) e evita definir "prioridade em execução" quando há várias CPUs (com N CPUs não existe um único `p_s`). Recomendo esta regra, citando a diferença na defesa.

**SS para esporádicas (p. 56–57):** o SS "foi introduzido com o objetivo de garantir a execução de tarefas esporádicas". Para garantir uma esporádica `(C_i, D_i, min_i)`, cria-se um SS **dedicado** a ela com `P_SS ≤ min_i` e `C_SS ≥ C_i`. Esse SS "assume os deadlines das requisições da tarefa associada".
- Se `D_i = min_i`: as prioridades seguem o RM.
- Se `D_i < min_i`: o RM pode falhar. Na Fig. 2.18, A(4,12), B(4,20) e SS(8,32) com `D_C = 10`: o SS fica com a menor prioridade e C perde o prazo em t=10. Nesse caso é preciso o **DM**: na Fig. 2.19, o SS fica com a prioridade mais alta, C executa em [0,8) e cumpre o prazo, e a reposição acontece em 32. **Nosso simulador só tem RM e EDF** (ver §5).

**Servidor de Troca de Prioridade (PE)** (p. 53): o capítulo cita, mas **não o descreve** ("Não será discutido neste texto"). O enunciado também não o pede.

---

## 3. Testes de escalonabilidade do capítulo

### 3.1 Base: utilização (§2.3.3, p. 21)
- `U_i = C_i / P_i` (periódica); `U_i = C_i / min_i` (esporádica). `U = Σ U_i` [1].
- "a soma dos fatores de utilização ... não ultrapasse o número de processadores": **`U ≤ m`**, "onde m é o número de processadores". Esse teste pode ser exato, necessário ou suficiente, "dependendo da política usada e do modelo de tarefas" (p. 21). **É a única menção a multiprocessador no capítulo.**
- Tipos de teste (p. 20–21): **suficiente** (quem passa é escalonável, mas o teste pode rejeitar conjuntos escalonáveis), **necessário** (quem falha certamente não é escalonável) e **exato** (as duas coisas).

### 3.2 RM (§2.4.1, p. 22–24)
Premissas: periódicas independentes, `D_i = P_i`, `C_i` constante, troca de contexto nula (p. 22).
- **Liu & Layland [2] (suficiente):** `U = Σ C_i/P_i ≤ n(2^(1/n) − 1)`. Tende a 0,69 (p. 23). Valores: n=1: 1; n=2: 0,828; n=3: 0,780; n=4: 0,757.
- **Períodos múltiplos do período da mais prioritária (harmônicos):** `U ≤ 1` é **necessário e suficiente** (p. 23).
- Exemplo (Tab. 2.1, p. 23): A(20,100), B(40,150), C(100,350): U = 0,753 ≤ 0,779 ⇒ escalonável.
- **Teste exato de [LSD89] para `D = P`** (§2.5.1, p. 27–29): `W_i(t) = Σ_{j≤i} ⌈t/P_j⌉·C_j` [4]. Basta verificar os pontos `S_i = { k·P_j | j ≤ i, k = 1..⌊P_i/P_j⌋ }` [6]; `T_i` é escalonável se existe `t ∈ S_i` com `W_i(t) ≤ t` [7]. Exemplo (Tab. 2.2): T1(10,20) e T2(25,50): `W_2(20)/20 = 1,75`, `W_2(40)/40 = 1,125`, `W_2(50)/50 = 1,1`. Todos maiores que 1 ⇒ não escalonável pelo RM (é a Fig. 2.6, com U = 1).

### 3.3 Prazo menor que o período, `D_i ≤ P_i` (§2.5.2, p. 29–32)
- **Análise de tempo de resposta (RTA) [8] (exata para prioridade fixa e `D ≤ P`):**
  `R_i = C_i + Σ_{j∈hp(i)} ⌈R_i / P_j⌉ · C_j`. Resolve-se por iteração a partir de `R_i⁰ = C_i` até `R_iⁿ⁺¹ = R_iⁿ`. O conjunto é escalonável se `R_i ≤ D_i` para todo i. "O método não converge quando a utilização ... for maior que 100%" (p. 30). **Vale para qualquer atribuição de prioridade fixa**, inclusive RM com `D < P`.
  Exemplo (Tab. 2.3, p. 31): A(2,10,6), B(2,10,8), C(8,20,16) ⇒ `R_A=2`, `R_B=4`, `R_C=16`. Serve de teste unitário.
- **Com release jitter** [9][10] (p. 32): `W_i = C_i + Σ_{hp(i)} ⌈(W_i + J_j)/P_j⌉·C_j` e `R_i = W_i + J_i`.
- **Prazo arbitrário, `D > P`** [11]–[14] (p. 32–34): janela com `q+1` ativações, `R_i = max_q (J_i + W_i(q) − q·P_i)`. Só é necessário se o simulador aceitar `prazo > periodo`.
- **Testes de utilização quando `D ≠ P`:** "passam a ser condições necessárias" (p. 26). Para o EDF, "a condição [3] continua a ser necessária porém não é mais suficiente" (p. 25).
- Com `D < P`, a política ótima de prioridade fixa é o **DM** (§2.4.3, p. 25–26), não o RM.
- (Bloqueio por mutex, PHP/PCP [15]–[18], p. 39–44: só importa se o B tiver mutex, Q-B1.)

### 3.4 EDF (§2.4.2, p. 24–25)
- **[3]:** `U = Σ C_i/P_i ≤ 1` é **necessário e suficiente** com as premissas a–d (`D = P`) (p. 25).
- Com `D < P`: [3] é só necessário. O teste exato estaria no Anexo A, que não está no PDF. **PROPOSTA (não está no capítulo):** teste de densidade, suficiente: `Σ C_i / min(D_i, P_i) ≤ 1`.

### 3.5 Como cada servidor entra no teste (capítulo)

| Servidor | O que o capítulo diz | Fórmula |
|---|---|---|
| **BS** | A garantia é só da carga periódica: U = 0,8 ≤ 0,828 no exemplo (p. 50). O BS **não entra**. | — |
| **PS** | "A interferência da tarefa servidora ... é no pior caso igual a ... uma tarefa com tempo de computação C_PS e período P_PS" (p. 51). | `Σ_{i=1..n} C_i/P_i + C_PS/P_PS ≤ (n+1)(2^(1/(n+1)) − 1)` (p. 51) |
| **DS** | Não pode ser tratado como periódica simples (p. 53). | **[19]** `U_P ≤ ln( (U_DS + 2) / (2·U_DS + 1) )`, "válida somente para um muito grande número de tarefas" (p. 53) |
| **SS** | "pode ser substituída no teste do RM ... por uma tarefa periódica com período P_SS e tempo de computação C_SS" (p. 55). | Liu & Layland com o SS como (n+1)-ésima tarefa. Limite assintótico **[20]** `U_P ≤ ln( 2 / (U_SS + 1) )` (p. 55–56), também só para n muito grande |
| **PE** | não descrito | [20] é "idêntica à obtida para o servidor PE" (p. 56) |

Tabela 2.7 (p. 56), com uma mesma carga periódica, tarefa 1 (2,10) e tarefa 2 (6,14): o maior servidor admissível é **DS (1,0; 5) = 20%**, **PE (1,33; 5) = 26,7%** e **SS (1,33; 5) = 26,7%**. O SS guarda a capacidade como o DS, mas admite um orçamento maior.

**Contas de conferência com os exemplos do capítulo** (mostram que os testes são suficientes, e às vezes pessimistas):
- PS da Fig. 2.15: U = 0,4 + 0,4 + 0,2 = **1,0** > 3(2^(1/3) − 1) = 0,780. O teste do PS **reprova**. Mas os períodos 5, 10 e 20 são harmônicos, então `U ≤ 1` é exato (p. 23) e o conjunto **é** escalonável. É um bom argumento na defesa para implementar também o caso harmônico ou a RTA.
- DS da Fig. 2.16: `U_DS = 0,2`; [19] dá `U_P ≤ 0,452`, mas `U_P = 0,8` ⇒ reprova. Correto: existe um padrão de chegadas que faz B perder o prazo (§2.4).
- SS da Fig. 2.17: U = 0,2 + 0,25 + 0,4286 = 0,879 > 0,780 (LL, n=3), e [20] dá 0,47 < 0,629. Os dois **reprovam**. Já a **RTA [8]**, com o SS como periódica (prioridades A > SS > B), dá `R_A = 1`, `R_SS = 3,5 ≤ 10` e `R_B = 14 ≤ 14` ⇒ **escalonável**, no limite.

### 3.6 PROPOSTAS para completar o teste dos servidores (não estão no capítulo)
- **DS com n finito sob RM:** `U_P ≤ n·[ ((U_DS + 2)/(2·U_DS + 1))^(1/n) − 1 ]`. Quando n → ∞, essa expressão tende a [19]. A fonte que conheço é Buttazzo, *Hard Real-Time Computing Systems*, cap. 5, com a hipótese de o DS ter a maior prioridade. O capítulo cita [But97], que deve ser a 1ª edição desse livro, mas não verifiquei a edição. Para o exemplo da Fig. 2.16 (n=2) dá 0,507 < 0,8 ⇒ reprova, coerente com o capítulo.
- **DS na RTA:** modelar o DS como periódica `(C_DS, T_DS)` com **jitter `J = T_DS − C_DS`** e usar a equação [9] do próprio capítulo. Isso capta o efeito back-to-back. No exemplo da Fig. 2.16, `R_B` passa de 20 ⇒ reprova, coerente.
- **Servidores sob EDF:** contar PS, DS e SS como `C_s/T_s` em `U ≤ 1`. Para o PS e para a variante dinâmica do SS (Dynamic Sporadic Server, de Spuri & Buttazzo; provavelmente é o [SpB96] citado no capítulo, mas a bibliografia não está no PDF), a literatura dá `U_P + U_s ≤ 1`. Para o **DS sob EDF**, não conheço um resultado que eu possa citar com segurança: tratar `U ≤ 1` como **aproximação** e dizer isso na defesa (ou recomendar PS/SS quando o usuário quiser garantia).

### 3.7 Esporádicas no teste
- **Capítulo:** a esporádica entra como periódica de período `min_i` (`U_i = C_i/min_i`, p. 21; `P_i ≡ min_i` nos testes, p. 27), porque garantir a frequência máxima garante as menores (p. 27).
- **Capítulo, com servidor:** um SS dedicado com `P_SS ≤ min_i`, `C_SS ≥ C_i` e `D_i ≤ min_i` garante a esporádica (p. 56). O SS entra no teste como periódica `C_SS/P_SS`.
- **Atenção à contagem dupla (PROPOSTA):** pelo B1.1, a esporádica executa **dentro** de um servidor. Somar `C_i/min_i` **e** `C_s/T_s` conta a mesma banda duas vezes: é seguro, mas pessimista. Duas opções:
  - (a) **Seguir o capítulo ao pé da letra:** somar `C_i/min_i` no U. É mais simples de defender e conservador.
  - (b) **Somar só os servidores** e exigir que a banda dos servidores cubra as esporádicas: `Σ_esp C_i/min_i ≤ Σ_{PS,DS,SS} C_s/T_s`, e, para garantia de prazo, que exista um SS com `C_SS ≥ C_i` e `T_SS ≤ min_i`.
  - Recomendo **(b)**: é a leitura coerente com o B1.1 e usa a regra da p. 56. Fica como decisão da dupla (§5).
- **Aperiódicas:** são carga dinâmica (p. 17). O capítulo **não** as põe no teste de projeto. Se forem *firm*, cabe um **teste de aceitação** na chegada (p. 49 e 58, citando [But97]), que o capítulo não detalha. Ver §5.

---

## 4. Multiprocessador

### 4.1 O que o capítulo diz
- Só a p. 21: `U = Σ U_i ≤ m`, "onde m é o número de processadores". Pode ser exato, necessário ou suficiente, conforme a política e o modelo [Kop92c].
- A p. 16 cita que um problema de escalonamento "envolve um conjunto de processadores" e que o caso geral é NP-completo.
- **Todo o resto do capítulo é monoprocessador:** RM, EDF, DM, RTA, PHP/PCP e **todos os servidores** (as regras usam "o processador" e "a prioridade em execução `p_s`"). O capítulo **não fala** de escalonamento global, partição, migração nem servidores em várias CPUs. Também não se aplica que "RM e EDF continuam ótimos com m CPUs": em escalonamento global, isso é falso.

### 4.2 PROPOSTA (não está no capítulo): teste para m CPUs, escalonamento global preemptivo
O nosso simulador faz escalonamento global com fila única: a cada tick roda as M tarefas de maior prioridade e não deixa CPU ociosa havendo pronta (A1.2, D10). A afinidade do D10 só escolhe **em qual** CPU cada tarefa roda, não **quais** rodam. Esse é exatamente o modelo ("global, preemptivo, work-conserving") dos testes abaixo. Hipótese dos testes: `D_i = P_i`; com `D < P`, troca-se `U_i` pela densidade `δ_i = C_i/min(D_i,P_i)`, que é a extensão usual e também uma proposta.

| # | Teste | Tipo | Fonte |
|---|---|---|---|
| N1 | `U ≤ m` e `U_max ≤ 1` (cada `C_i ≤ P_i`) | **necessário** (qualquer algoritmo) | o próprio capítulo, p. 21 (para `U ≤ m`) |
| E1 | **EDF global (GFB):** `U ≤ m − (m − 1)·U_max` | suficiente | Goossens, Funk & Baruah, "Priority-Driven Scheduling of Periodic Task Systems on Multiprocessors", *Real-Time Systems* 25(2–3), 2003 |
| R1 | **RM global:** `U ≤ (m/2)·(1 − U_max) + U_max` | suficiente | Bertogna, Cirinei & Lipari, "New schedulability tests for real-time task sets scheduled by deadline monotonic on multiprocessors", OPODIS 2005 (lembro a fórmula com segurança razoável; conferir no artigo antes de citar na defesa) |
| R2 | **RM-US[m/(3m−2)]:** `U ≤ m²/(3m − 2)` | suficiente, **mas para o RM-US** (tarefas com `U_i > m/(3m−2)` recebem a maior prioridade), **não para o RM puro** | Andersson, Baruah & Jonsson, "Static-Priority Scheduling on Multiprocessors", RTSS 2001. **Não recomendo:** muda a política, e com m=1 a fórmula dá 1, o que é falso para o RM puro (Fig. 2.6 do capítulo, U = 1, perde prazo). Não usar sem conferir a fonte |

Propriedades úteis para a defesa:
- **Efeito Dhall** (Dhall & Liu, "On a real-time scheduling problem", *Operations Research* 26(1), 1978): com RM ou EDF globais, um conjunto com U pouco acima de 1 pode falhar **qualquer que seja m**. Exemplo: m tarefas leves (2ε, 1) e uma pesada (1, 1+ε). É por isso que `U ≤ m` **não basta** e que E1 e R1 penalizam `U_max`.
- Com m=1: E1 vira `U ≤ 1`, igual ao [3] do capítulo. R1 vira `U ≤ (1 + U_max)/2`, que costuma ser **pior** que Liu & Layland. Por isso, **com m=1, usar os testes do capítulo**.
- Servidores PS e SS entram como tarefas `C_s/T_s` comuns. Um servidor é **uma** tarefa sequencial, então nunca ocupa duas CPUs (ver §5). O DS continua com a ressalva da §3.6, e não conheço limite global para ele que eu possa citar.
- Exemplo rápido: m=2 e três tarefas (6,10), com U = 1,8. N1 passa (1,8 ≤ 2); E1: 2 − 0,6 = 1,4 < 1,8 ⇒ **não garantido**; R1: 1·0,4 + 0,6 = 1,0 < 1,8 ⇒ não garantido.

### 4.3 Recomendação (a mais simples de defender oralmente)
1. **m = 1:** testes do capítulo. RM: Liu & Layland [2], com PS e SS como tarefas e o DS por [19] ou pela fórmula de n finito. Se reprovar, aplicar a **RTA [8]**, que é exata, está no capítulo e resolve os exemplos 2.15 e 2.17. EDF: `U ≤ 1` [3].
2. **m > 1:** primeiro **N1** (do capítulo). Se `U > m`: "certamente não escalonável". Depois **E1 (GFB)** para EDF e **R1** para RM.
3. Mostrar ao usuário **três vereditos**: *garantido* (passou no suficiente), *não garantido* (passou no necessário, falhou no suficiente) e *impossível* (falhou no necessário).

A fórmula **mais fácil de explicar oralmente é a GFB**, `U ≤ m − (m−1)·U_max`: "no pior caso, uma tarefa pesada desperdiça até `U_max` de capacidade em cada uma das outras m−1 CPUs". Ela se reduz ao `U ≤ 1` do capítulo quando m=1. Para o RM, a R1 tem a mesma forma, "metade da capacidade das CPUs restantes".

---

## 5. Pontos ambíguos: a dupla decide ou pergunta ao professor

Para cada ponto: a pergunta e um **padrão proposto** (isolar num ponto do código com `// PERGUNTA EM ABERTO Q-xx`; sugiro abrir novos IDs a partir de Q-B4 em `enunciado.md` §5).

1. **Aperiódicas/esporádicas sem nenhum servidor declarado.** Rejeitar no B3 ou usar um BS implícito? *Padrão:* **BS implícito com aviso**. Não interfere nas periódicas (B1.1), não faz o carregamento falhar (A3.3.7) e segue a regra "na dúvida, aceitar com aviso".
2. **Campos `duracao`/`periodo` de um `BSxx`.** O BS do capítulo não tem parâmetros. *Padrão:* ignorar `duracao` e `periodo` do BS, com aviso. O BS não entra no teste.
3. **Servidor em várias CPUs.** Um servidor pode executar duas aperiódicas ao mesmo tempo em duas CPUs? *Padrão:* **não**. Servidor = **uma** tarefa periódica, sequencial, que roda em no máximo uma CPU por tick (como qualquer tarefa; B2 diz "como sendo tarefas periódicas"). Para paralelismo, o usuário declara mais servidores (PS01, PS02…).
4. **Posse da aperiódica (B2.2).** Quando o orçamento acaba no meio de uma aperiódica, ela volta para a fila (podendo ir para outro servidor) ou fica presa ao servidor que a pegou? *Padrão:* **fica com o servidor**, porque o B2.2 diz que ela fica "inacessível para outros servidores". É mais simples e não divide uma aperiódica entre servidores.
5. **BS com N CPUs.** No capítulo, o BS executa "quando a fila de prontos ... de periódicas está vazia". Com N CPUs, isso vira: executa aperiódica numa CPU que ficaria ociosa. Um BS executa uma aperiódica por vez (item 3) ou todas as CPUs livres podem executar aperiódicas? *Padrão:* uma aperiódica por BS, por coerência com o item 3. Perguntar ao professor.
6. **A1.2 × servidor sem orçamento.** Com PS/DS/SS sem capacidade, uma CPU pode ficar **desligada** enquanto há aperiódica esperando. Isso fere o A1.2 ("não devem existir tarefas na fila de prontos e CPUs sem uso")? *Padrão:* a aperiódica que espera orçamento **não está na fila de prontos**: está na fila do servidor ("aguardando servidor"), então a CPU pode desligar. É fiel ao capítulo (no PS, D espera de 12 a 15). Justificar na defesa e perguntar.
7. **Momento da verificação do PS.** O PS confere a fila no **instante da ativação** ou quando seria despachado (se não for o mais prioritário, pode chegar aperiódica entre a ativação e o despacho)? O capítulo só mostra o PS de maior prioridade, caso em que as duas leituras coincidem. *Padrão:* conferir **na ativação**, depois de processar as chegadas do mesmo tick (texto da p. 51: "Na ativação da servidora ... não existe carga aperiódica e a sua capacidade é entregue").
8. **Início do intervalo ativo do SS** (ver §2.5, regra 5). *Padrão:* início do **consumo**, que é conservador.
9. **Prazo das aperiódicas.** O capítulo as trata sem prazo, em FIFO (p. 58), mas o arquivo tem `prazo`. *Padrão:* prazo absoluto = chegada + `prazo` (se `prazo > 0`). A perda é **marcada no Gantt** (A3.3), mas não muda a ordem da fila. Com `prazo = 0`, a aperiódica não tem prazo. Perguntar se a fila deve ser por prazo (EDF na fila) em vez de FIFO.
10. **Teste de aceitação de aperiódica (B3).** "Antes de qualquer tarefa ser aceita ... incluindo aperiódicas". O capítulo não dá o teste (remete a [But97]). *Padrão:* aceitar a aperiódica se houver servidor (ou BS implícito); ela não entra no U. Se a dupla quiser garantia (aperiódica *firm*), uma **PROPOSTA** simples para o PS: a aperiódica termina até `chegada + (⌈W/C_s⌉ + 1)·T_s`, onde W é o trabalho na fila do servidor incluindo ela, desde que o conjunto do servidor seja escalonável. Para DS e SS isso é só estimativa.
11. **Esporádicas no teste:** contar `C_i/min_i` no U (capítulo, p. 21) ou só verificar a banda dos servidores (§3.7)? *Padrão:* opção (b) da §3.7, com aviso quando não há SS que a cubra.
12. **Esporádica com `prazo < |periodo|` sob RM** (Fig. 2.18: pode perder o prazo; o capítulo manda usar DM, que não temos). *Padrão:* aceitar, mostrar a perda, e o teste avisa que o RM não garante (usar a RTA com as prioridades RM para detectar).
13. **Admissão incremental e A3.3.7.** O B3 diz testar "antes de qualquer tarefa ser aceita". Se o teste recusa tarefas de um arquivo **válido**, o arquivo ainda "carrega" (não é falha grave), mas tarefas ficam de fora; e o cenário G2 do A (RM perde prazo com U = 1) deixaria de ser simulável. *Padrão:* admitir **na ordem do arquivo**; cada tarefa entra se o conjunto atual mais ela passa no teste. As recusadas aparecem com o motivo (A5). **Perguntar** se deve haver um modo "simular mesmo assim", que seria útil para mostrar perda de prazo na defesa.
14. **Qual veredito recusa?** Recusar só quando falha o necessário (`U > m`) ou também quando falha o suficiente? *Padrão:* recusar quando falha o **suficiente** (é o que "garantir" significa), com o veredito em três níveis na mensagem.
15. **Fim dos servidores (A4.4: periódica termina após 10 ativações).** O servidor também para após 10 períodos, mesmo com aperiódica pendente? *Padrão:* o servidor vive enquanto houver periódicas ativas **ou** aperiódicas/esporádicas pendentes ou futuras. Perguntar.
16. **Campo `prazo` dos servidores.** Sob RM, a prioridade é pelo período e o prazo não importa. Sob EDF, o prazo do job do servidor é `ativação + prazo` ou `+ periodo`? *Padrão:* `+ prazo`, se `0 < prazo ≤ periodo`; senão, `+ periodo`.
17. **Servidores sob EDF** (o capítulo não cobre; Anexo A ausente). *Padrão:* PS/DS com prazo de job = fim do período; SS com prazo = `RT` do intervalo (variante DSS). Declarar na defesa que é extensão da dupla.
18. **Violação do intervalo mínimo da esporádica (B1.3).** Rejeitar a linha inteira ou só a ocorrência violadora? *Padrão:* descartar só a ocorrência violadora, com aviso (linha, ocorrência, intervalo encontrado × mínimo). Assim o arquivo carrega (A3.3.7).
19. **Erros nos dados do capítulo** que podem confundir na defesa: as prioridades trocadas nas tabelas das Figs. 2.15 e 2.16; o rótulo "servidora PS" na Fig. 2.16; "figura 2.16" no texto do BS, que deveria ser 2.14. Seguir o **texto** e o RM, não as tabelas.

---

## 6. Resumo operacional (para quem vai codar)

Ordem proposta dentro do tick `t`, a encaixar na ordem fixa de `design.md` §6:
1. Liberações de periódicas e chegadas de aperiódicas/esporádicas (estas entram na fila global de aperiódicas, FIFO).
2. Reposições: PS/DS em `t = ingresso + k·T_s` ⇒ `cap = C_s`; SS ⇒ aplicar as `(RT == t, qtd)`.
3. PS na ativação com fila vazia (e sem aperiódica em posse) ⇒ `cap = 0` até a próxima ativação.
4. Servidores com `cap > 0` e trabalho (aperiódica em posse, ou retirada da fila em FIFO, B2.2) ficam **prontos** na sua prioridade (RM: pelo `T_s`). Sem trabalho ou sem capacidade, **não competem** por CPU.
5. Escalonar (as M melhores, D10). O servidor que executa consome 1 de `cap` por tick e 1 da aperiódica em posse.
6. Fim do tick: aperiódica concluída ⇒ ícone de término. PS com fila vazia ⇒ `cap = 0`. SS: fechar o intervalo ativo e agendar a reposição se a fila esvaziou ou `cap == 0`.

Teste (B3) em uma função pura `admit(snapshot, task)` (design.md §14): calcula U só com periódicas e PS/DS/SS (o BS não entra), aplica a §4.3 e devolve *garantido / não garantido / impossível* com o motivo. Usar `double` com tolerância (ex.: `1e-9`) nas comparações; a RTA pode ser toda em inteiros.
