# Projeto B — Checklist de requisitos

> **Fonte:** "Simulação de um Sistema Operacional Multitarefa de Tempo Compartilhado", versão 0.7 (15/10/26), Prof. Dr. Marco Aurélio Wehrmeister.
>
> **Regra:** marcar `[x]` somente quando o item estiver **implementado e testado**.
>
> Os códigos são `RGn` para requisitos gerais e `Bn.n` para o Projeto B, seguindo a numeração do enunciado.
>
> O Projeto B é um *refinamento* do A. A confirmar com o professor: todos os requisitos do A continuam valendo?

---

## Requisitos gerais (obrigatórios em A e em B)

### RG1 — Tipo de sistema
- [x] Simula a execução de tarefas num SO multitarefa **preemptivo de tempo compartilhado**. *(auditoria final: RM/EDF preemptivos com aperiódicas, esporádicas e servidores; preempções conferidas em B1-1, B1-2, B2-2 a B2-5)*

### RG2 — Processadores
- [x] O computador simulado tem mais de um processador capaz de executar as tarefas. *(B1-6, B2-5 e B2-6 com 2 CPUs; fuzz B1/B2 com 1–3 CPUs)*
- [x] A quantidade de processadores é configurada pelo usuário. *(arquivo e `SetCpuCount`, também no B: B3-8)*
- [x] Mínimo de 1 e máximo de N processadores. *(1 a 64, D12; sem mudança no B)*

### RG3 — Visualização gráfica
- [x] Mostra a execução das tarefas ao longo do tempo, para cada processador. *(linha por tarefa e painel de CPUs com "A1 (SS01)", D62; PNG do exemplo do professor e do caso do professor conferidos na auditoria)*
- [x] Todos os eventos importantes/relevantes aparecem claramente. *(chegada e término de cada ocorrência da aperiódica/esporádica, perda de prazo da aperiódica, ativação do servidor; capacidade esgotada e reposição do SS acrescentadas na auditoria, D65; B2-2 a B2-5)*
- [x] Cada tipo de evento tem um elemento gráfico distinto. *(12 ícones, um por tipo, `drawIcon`; o despacho fica só no registro; D65)*
- [x] A visualização tem uma legenda desses elementos. *(a mesma `paintLegend` na tela, no PNG e no SVG, D64, D65)*
- [x] Indica claramente em qual processador cada tarefa está executando. *(`CPUk` na barra da aperiódica e painel de CPUs; o servidor, sem CPU própria, aparece hachurado, D59, D62)*

### RG4 — Controle e configuração
- [x] O software é configurável. *(arquivo de configuração com os tipos do B: P13, `testParserSporadic`)*
- [x] O usuário controla a simulação. *(passo a passo, ir para um instante e modo completo; `runToEnd` termina com servidores, fuzz B2)*
- [x] O usuário controla as características do sistema simulado. *(`AddTask` de servidor, aperiódica e esporádica; `SetDuration` muda a capacidade do servidor; `testServerEdits`, `testAperiodicEdits`)*
- [x] É possível avançar a simulação. *(fuzz de edição B, auditoria final)*
- [x] É possível retroceder a simulação. *(ida e volta de 20 passos em `testServerEdits` e `testAperiodicEdits`; fuzz de edição B com retroceder e pular)*
- [x] O estado atual de cada tarefa pode ser modificado manualmente em qualquer passo/estágio. *(edições em aperiódicas, esporádicas e servidores, recusas com motivo, D48; fuzz de edição B: 200 sistemas com servidor, aperiódica e esporádica, invariantes e determinismo)*

### RG5 — Execução sem instalação
- [x] Executa sem instalar biblioteca extra, software, runtime ou equivalente. *(auditoria final: `cmake --install` numa pasta nova e `sim_gui --exportar` com o PATH reduzido a `C:\Windows\System32`: exportou o PNG/SVG do exemplo do professor)*
- [ ] Testado num computador limpo, sem nada instalado.

### RG6 — Comentários
- [x] Todo o código-fonte está comentado. *(auditoria final: `git diff entrega-A..main -- simulador/` lido; cabeçalhos da interface completados com os requisitos B)*
- [x] Os comentários explicam o que cada parte/função/componente faz. *(funções novas do B documentadas no .h ou logo acima da definição)*
- [x] Os comentários explicam as razões/justificativas de todas as decisões de implementação. *(citam R1–R18, D31–D73 e as perguntas em aberto no ponto único de decisão)*

---

## Projeto B

### B1 — Novos tipos de tarefa
- [x] Criação e execução de tarefas **aperiódicas**. *(Etapa B1: arquivo e `AddTask`; sem servidor executam disputando a CPU, D35; testes B1-1 a B1-3, B1-6)*
- [x] Criação e execução de tarefas **esporádicas**. *(Etapa B1, D31/D33; testes B1-4 e `testAperiodicEdits`)*

**B1.1 — Não interferência**
- [x] Tarefas aperiódicas e esporádicas não interferem no escalonamento das periódicas. O enunciado diz "periódicas ou esporádicas", mas provavelmente quer dizer "aperiódicas ou esporádicas" (confirmar, Q-B3). *(Com servidor, elas só executam dentro de um servidor (invariante 12): com BS as periódicas ficam idênticas ao sistema sem aperiódicas (B2-1, fuzz B1 e fuzz B2); com PS/DS/SS a interferência é só a do próprio servidor, que é uma periódica com capacidade C e período T (B2-2 a B2-4). Sem servidor, por resposta do professor de 26/11/2026, elas concorrem direto, D35.)*
- [x] Essas tarefas são executadas por um dos servidores do capítulo "Escalonamento de Tempo-Real". *(Etapa B2: BS, PS, DS e SS, D39–D47; testes B2-1 a B2-5)*
- [x] O usuário escolhe o servidor. *(pelo prefixo do id BSxx/PSxx/DSxx/SSxx, D37; política de cada tipo na Etapa B2)*

**B1.2 — Tarefa aperiódica**
- [x] É indicada no arquivo por `periodo = 0`.
- [x] O valor fica guardado na TCB da tarefa (o enunciado escreve "TCP").

**B1.3 — Tarefa esporádica**
- [x] É indicada no arquivo por `periodo < 0`.
- [x] O valor absoluto de `periodo` é o tempo mínimo entre duas ocorrências consecutivas.
- [x] As ocorrências são lidas de `lista_eventos` no formato `instante01,instante02,...`.
- [x] Cada instante é relativo à criação da tarefa (ex.: criada em 10, o instante 0 fica pronto em 10 e o 5 fica pronto em 15).
- [x] Ao ler a linha, o simulador verifica a propriedade de tempo mínimo entre execuções consecutivas.
- [x] Violação dessa propriedade é reportada ao usuário com o motivo. *(revisão final, D70: aviso com a linha, os dois instantes, a distância e o mínimo; a esporádica fica fora da simulação e o arquivo carrega, A3.3.7; na Tela 4 a tarefa não é criada)*

### B2 — Servidores
- [x] O usuário indica um ou mais servidores como tarefas periódicas. *(P13; B2-6 com dois servidores)*
- [x] O tipo do servidor vem do prefixo do ID:
  - [x] `BSxx` — Background Server.
  - [x] `PSxx` — Polling Server (o enunciado escreve "Pooling").
  - [x] `DSxx` — Deferrable Server.
  - [x] `SSxx` — Sporadic Server.
- [x] O `xx` (número inteiro) diferencia servidores do mesmo tipo.
- [x] O prefixo é reconhecido sem diferenciar maiúsculas e minúsculas (herdado do A3.3.2).

**B2.1 — Campos dos servidores**
- [x] Os demais campos da linha mantêm a mesma semântica.
- [x] Esses campos definem o comportamento de cada servidor, conforme a seção 2.8 do capítulo "Escalonamento de Tempo-Real". *(`duracao` = capacidade C, `periodo` = T, `prazo` ordena o EDF (R4); o BS ignora os três, com aviso (R3); D42–D45; testes B2-1 a B2-5, B2-7)*

**B2.2 — Fila compartilhada**
- [x] Todos os servidores acessam a fila de tarefas aperiódicas/esporádicas prontas.
- [x] Cada servidor escolhe uma tarefa conforme a sua política de escalonamento.
- [x] A tarefa escolhida sai da fila e fica inacessível para os outros servidores. *(`servedBy`, R5, D41; B2-5, B2-6, invariante 11)*

### B3 — Teste de escalonabilidade
O enunciado escreve "escalabilidade".
Teto pela resposta do professor (R10): EDF U ≤ m; RM U ≤ m·n(2^(1/n) − 1) (D49–D58).
- [x] O teste roda antes de qualquer tarefa ser aceita e incluída no sistema. *(na carga, tarefa a tarefa na ordem do arquivo, D49; B3-1 a B3-7)*
- [x] O teste também avalia tarefas criadas durante a execução. *(`AddTask`, D54; B3-8)*
- [x] O teste considera tarefas periódicas. *(C/T; B3-1 a B3-3)*
- [x] O teste considera tarefas aperiódicas. *(avaliadas e aceitas sem somar em U: Q-B11, D51; B3-6, B3-8)*
- [x] O teste considera tarefas esporádicas. *(sem servidor C/\|periodo\|, com servidor não somam, D50; B3-5)*
- [x] O teste considera os servidores. *(PS/SS como C_s/T_s; DS como C_s/T_s no EDF e, no RM, no teto pela eq. [19] do capítulo, D68; o BS não entra, R3; B3-4, R-4)*
- [x] Uma tarefa recusada pelo teste é reportada ao usuário com o motivo. *(aviso da carga com U antes, U com a tarefa e o teto; `ignoredReason`; mensagem do `EditResult`, D57; B3-1, B3-8)*

### B4 — Visualização
- [x] O Gantt mostra claramente quando um servidor está executando. *(hachura "\" na cor do servidor, sem rótulo de CPU, D59; `testGanttCells`; conferido no PNG/SVG exportado)*
- [x] O Gantt mostra claramente quando uma tarefa aperiódica/esporádica está executando. *(cor sólida + borda tracejada grossa preta e branca + `CPUk`, com ou sem servidor, D60; no painel de CPUs, "A1 (servidor)" quando cabe, D62)*
- [x] Usa um elemento visual distinto, como preenchimento não sólido ou borda de espessura/padrão diferente (sugestão do enunciado). *(as duas sugestões: preenchimento hachurado no servidor, borda tracejada grossa na aperiódica; distintos do pontilhado preto da suspensa e da hachura cinza da CPU desligada, D59–D61)*
- [x] A legenda inclui esses novos elementos (herdado do RG3). *(duas entradas novas, sempre presentes, na tela, no PNG e no SVG, D64)*

### Entrega (mesmas regras do A)
- [x] PDF com todas as telas, cada elemento visual e a origem da informação: `telas_projeto_b.pdf` (substitui o do A).
- [x] Exemplo de configuração do B: `exemplo_b.txt` (PS, SS, aperiódicas, esporádica e uma recusa do B3), explicado no PDF.
- [x] `simulador/` com 19 arquivos, sem subpastas, sem zip; build do zero sem warnings, `sim_tests` verde, `dist/` com PATH reduzido (06/12/2026).
- [ ] Upload no Moodle, arquivo por arquivo.

---

## Pendências a confirmar com o professor

- [ ] Todos os requisitos do Projeto A continuam valendo no B?
- [ ] No B1.1, a não interferência é das tarefas "aperiódicas ou esporádicas"?
- [ ] Os objetivos 2 e 3 do enunciado citam mutex, inversão de prioridade e impasse, mas o B não detalha requisitos para eles. Precisam ser implementados? **Decidida pela equipe (02/12/2026): não implementar; nenhum requisito do B detalha nem define formato; confirmar com o professor** (Q-B1). Os campos-gancho do `Model.h` ficam.
- [ ] Os eventos da `lista_eventos` além das ocorrências esporádicas (mutex, E/S, envio/recebimento) entram no B? Em que formato?
- [ ] Quando um servidor termina? Padrão: depois de ≥ 10 ativações e sem aperiódica/esporádica pendente ou futura (Q-B9, D47).
- [ ] BS com várias CPUs executa uma aperiódica por CPU livre? (Q-B10, D42)
- [ ] Como o teste avalia as aperiódicas? Padrão: aceitas sem somar em U (Q-B11, D51).
- [ ] O teste roda também em edições que não criam tarefa (duração, período, CPUs, algoritmo)? Padrão: não (Q-B12, D56).
