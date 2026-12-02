# Respostas do professor sobre o Projeto B (canal da turma, 26/11/2026)

> Fonte: conversa no canal da turma entre o Prof. Marco Wehrmeister e um colega (Vinícius), repassada pelo Arthur em 02/12/2026. A §1 transcreve as respostas **sem alteração**. A §2 traz a **leitura da equipe**: quando houver conflito, a transcrição (§1) vence a leitura (§2).
> Ordem de autoridade (`enunciado.md`): enunciado → **estas respostas** → `design.md` → `projeto-b-teoria.md` (propostas).

---

## 1. Transcrição

### Perguntas do colega
1. No capítulo, o BS não tem capacidade nem período: executa aperiódicas sempre que não há periódica pronta. Já o enunciado (B2.1) diz que os campos da linha "definem como cada servidor vai se comportar". Os campos duração e período do BS devem limitar a execução (capacidade por período, mantendo a prioridade mais baixa)? Ou o BS executa sem limite sempre que a CPU estiver livre, como no capítulo?
2. O capítulo só trata servidores com RM. No EDF, que prazo usar para dar prioridade ao servidor?
3. Se o servidor perde a CPU ou fica sem capacidade no meio do atendimento, a aperiódica continua presa a ele até terminar?
4. Um servidor pode atender duas aperiódicas ao mesmo tempo em CPUs diferentes? Ou, por ser uma tarefa, ocupa no máximo uma CPU por vez?
5. O capítulo define o intervalo ativo pela prioridade que está executando no processador, o que não tem tradução direta com várias CPUs. Podemos considerar que o intervalo começa quando o servidor tem pedido pendente e capacidade e termina quando fica sem pedido ou sem capacidade, com a reposição em "início do intervalo + período"?
6. Quando não há nenhum servidor e chega uma aperiódica, o simulador cria um Background Server automaticamente. Se o usuário remover todos os servidores durante a simulação e ainda houver aperiódicas pendentes, esse BS deve ser recriado automaticamente?

### Respostas do professor, 19:36 (a outra pergunta, cujo texto não veio na conversa)
> Conforme definido no capítulo fornecido para leitura. Se não tiver nada explicito, tratar como sendo FIFO
> Considerar o nr de CPUs como multiplicador do teto do uso do processador do algoritmo, p.ex. EDF o teto é 1, 2 CPUs o teto é 2, 3 CPUs o teto é 3, etc.
> Limite é 100. Todas as instâncias vão estar especificadas no arquivo de caso de teste
> Se não tiver nenhum servidor, as tarefas aperióricas concorrem com as periódicas diretamente

### Exemplo de arquivo enviado pelo professor, 19:39
```
EDF;2;1
t01;0000FF;0;12;35;35;
t02;00FF00;0;09;45;45;
t03;FF0000;0;13;65;65;
t04;000055;0;10;85;85;
t05;005500;0;15;95;95;
```

### Respostas às perguntas 1 a 6, 19:44 (na ordem)
> 1. Seguir exatamente o que diz no capítulo
> 2. O servidor é uma tarefa periódica e deve ser tratada como tal
> 3. Sim
> 4. Não, o servidor é uma tarefa e cada CPU só pode rodar uma tarefa;
> 5. Não entendi a pergunta;
> 6. Se o BS foi definido no caso de teste sim, senão, as aperiódicas concorrem diretamente com a CPU pelas tarefas periódicas

### Aviso para a turma, 20:15–20:16
> Fiquem atentos na particularidade da implementaçào de cada servidor, em sepecial o DS e SS. Vejam os diagramas de gantt nas figuras que mostram esses servidores atendento as tarefas aperiódicas.
>
> ainda sobre o item 1, vejam o que está escrito na seção 2.8.2. Se a tarefa aperiódica não tem deadline (valor zero), então é FIFO; se ela tem deadline, o escalonamento dentro do servidor deve considerar essa informação (p.ex. usar EDF)

### Esclarecimento sobre o SS, 22:59–23:19
O colega reformulou a pergunta 5. O SS começa o intervalo ativo quando há aperiódica pendente e capacidade, termina quando acabam as aperiódicas ou a capacidade, e repõe em início do intervalo + período.
> Prof.: Entendo que o SS é global. P.ex., se o SS tem capacidade 5, e 2 tarefas aperiodicas (duração = 3) são executadas em 2 CPUs paralelamente iniciando no instante 5, no instante 10 toda a capacidade do SS foi exaurida e uma das tarefas aperiodicas tem que ser interrompida. Digamos que a reposição da capacidade do SS acontece a cada 10 u.t., no instante 15, o SS recupera as 5 u.t. (100%) e já imediatamente executa a tarefa aperiodica que tinha sido interrompida. Acho que o exemplo é exatamente que você descreveu, certo?

O colega lembrou que antes o professor tinha dito "no máximo uma CPU" e perguntou se as duas aperiódicas executam ao mesmo tempo.
> Prof.: O SS é global, logo, uma capacidade global que pode ser consumida em uma ou mais CPUs. Então, no exemplo, se a capacidade é 5, e A1 e A2 iniciarem exatamente no mesmo tempo, em 2.cpus simultaneamente, a capacidade do SS se esgota 2.5 u.t. depois que A1 e A2 iniciaram. Consequentemente, ambas não terminam e tem que esperar o tempo de renovação da capacidade do SS. Compreendeu?

---

## 2. Leitura da equipe (o que muda na implementação)

| # | Assunto | Regra adotada | Origem |
|---|---|---|---|
| R1 | Aperiódicas sem nenhum servidor declarado | Concorrem **direto** com as periódicas, na fila de prontos global, pelo RM/EDF. **Não** se cria BS implícito. | 19:36 e resposta 6 |
| R2 | Remover todos os servidores durante a execução | Não se recria nada: as aperiódicas pendentes passam a concorrer direto (R1) | Resposta 6 |
| R3 | BS | Exatamente como no capítulo: sem capacidade nem período efetivos; executa aperiódicas só quando não há periódica pronta | Resposta 1 |
| R4 | Servidor no EDF | É uma tarefa periódica comum: prazo absoluto = ativação + prazo da linha (D8: prazo 0 = período) | Resposta 2 |
| R5 | Aperiódica retirada da fila por um servidor | Fica presa a ele até terminar, mesmo se o servidor perder a CPU ou a capacidade (B2.2: inacessível aos outros) | Resposta 3 |
| R6 | Ordem dentro do servidor/fila de aperiódicas | Sem prazo (0) → FIFO; com prazo → EDF pelo prazo absoluto. Sem regra explícita → FIFO | 19:36 e 20:16 (§2.8.2) |
| R7 | Paralelismo do servidor | A **capacidade é global**: um servidor pode atender várias aperiódicas **ao mesmo tempo em CPUs diferentes**, uma por CPU ("cada CPU só pode rodar uma tarefa"), e cada CPU consome 1 u.t. de capacidade por tick. A resposta 4 ("não") foi revista às 23:19. **Q-B6, decidida pela equipe em 02/12/2026:** a regra foi dita para o SS, mas vale para todos os servidores com capacidade (PS, DS e SS), por coerência | 22:59–23:19 |
| R8 | Capacidade fracionária (o professor fala em 2,5 u.t.) | O tempo é inteiro (D3). Num tick, só executam tantas aperiódicas quanto a capacidade restante permite, na ordem de R6. Ex.: capacidade 5 e 2 aperiódicas → 2 + 2 + 1 (a 2ª espera a reposição). **PERGUNTA EM ABERTO Q-B7** | Equipe |
| R9 | Intervalo ativo e reposição do SS | Começa quando há pedido pendente **e** capacidade; termina quando acabam os pedidos ou a capacidade; reposição = início do intervalo + período do SS, repondo o que foi consumido no intervalo | Colega + "certo?" (23:07–23:19) |
| R10 | Teste de escalonabilidade com m CPUs | Teto do algoritmo × número de CPUs: EDF → U ≤ m; RM → U ≤ m · n(2^(1/n) − 1) | 19:36 |
| R11 | "Limite é 100. Todas as instâncias vão estar especificadas no arquivo" | Contexto da pergunta não veio. Leitura provável: os casos de teste trazem todas as instâncias explicitamente (ex.: os instantes das esporádicas) e algum limite é 100. **PERGUNTA EM ABERTO Q-B8:** confirmar a que se refere. Não muda nada no código até lá | 19:36 |
| R12 | DS e SS | Conferir a implementação contra as **figuras de Gantt** do capítulo (Figs. 2.15/2.16 e as do SS), não só contra o texto | 20:15 |

### Exemplo EDF do professor (útil para o teste do B3)
U = 12/35 + 9/45 + 13/65 + 10/85 + 15/95 ≈ 0,3429 + 0,2 + 0,2 + 0,1176 + 0,1579 = **1,0184 > 1**. Com 1 CPU, o EDF não é escalonável: o teste do B3 (R10) aceita t01–t04 (U ≈ 0,8605) e **recusa t05** com o motivo (U passaria de 1). Esse é um bom caso de teste dourado.
