# Prompt — Revisão completa do Projeto B antes da defesa

> Cole o texto abaixo (da linha "Você vai fazer..." até o fim) no Claude Code ou no Codex, com o repositório `OS-Simulator` aberto. Ele foi escrito para um agente que ainda não conhece o projeto.

---

Você vai fazer a **revisão completa e independente do Projeto B** do simulador de sistema operacional multitarefa (UTFPR, Sistemas Operacionais, Prof. Marco Aurélio Wehrmeister). O Projeto B foi implementado por um integrante da dupla (Arthur) e está na `main`, com a tag `entrega-B`. Eu (Gabriel) sou o outro integrante e preciso saber, com evidência, se o projeto atende **tudo** o que o enunciado e o professor pediram e se está pronto para a apresentação. **A defesa é em 07/12/2026.**

O objetivo não é confiar no que os documentos dizem, e sim **verificar**: ler o código, compilar, rodar os testes, criar testes próprios fora do repositório, simular casos à mão e comparar.

## 1. Regras desta revisão

1. **Não altere nada no repositório** (código, documentos, branches) sem me pedir. Esta tarefa é de análise. Testes, sondas e scripts próprios vão para a pasta temporária (scratchpad), nunca para `simulador/`.
2. **Ordem de autoridade** quando houver conflito: (1) enunciado v0.7 (`docs/enunciado.md` §2) → (2) respostas do professor (`docs/enunciado.md` §4 e `docs/respostas-professor-b.md` §1 e §1.1, a transcrição) → (3) o capítulo "Escalonamento de Tempo Real" (`docs/ref/2-Sistemas de Tempo Real - Capitulo 2-full.pdf`), que o enunciado manda seguir e o professor reforçou ("seguir exatamente o que diz no capítulo"); as adaptações para várias CPUs e tempo inteiro vêm das respostas do professor → (4) leitura da equipe (`respostas-professor-b.md` §2) → (5) decisões em `docs/design.md` → (6) resumos e propostas em `docs/projeto-b-teoria.md` (confira cada afirmação dele contra o capítulo).
3. **Nunca invente respostas do professor.** O que estiver em aberto segue o padrão adotado em `enunciado.md` §5; se o padrão parecer arriscado, diga por quê e me pergunte.
4. **Nunca afirme que algo funciona sem ter compilado e testado.** Para cada conclusão, cite a evidência: comando e saída, teste, arquivo e função, ou cálculo à mão.
5. Não instale ferramentas nem altere o ambiente sem perguntar. Não faça commit, push nem merge.
6. Respostas e relatório em português.
7. Se encontrar algo grave, não pare a revisão: registre, siga e priorize no relatório.

## 2. Ambiente (dicas de quem já trabalhou nele)

- Windows 10; Qt 6.12.0 MinGW em `C:\Qt`. No Git Bash: `export PATH="/c/Qt/Tools/CMake_64/bin:/c/Qt/Tools/Ninja:/c/Qt/6.12.0/mingw_64/bin:/c/Qt/Tools/mingw1310_64/bin:$PATH"`.
- Compilar: em `simulador/`, `cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.12.0/mingw_64` e `cmake --build build`. Testes: `build/sim_tests.exe` (completo), `--rapido`, `--grid`.
- **Caminhos com mais de 260 caracteres quebram o Ninja.** Para o build limpo, use uma pasta de caminho curto no scratchpad.
- **Heredoc no Bash pode perder barras invertidas** (`\\n` vira quebra de linha real). Scripts de teste com `\n` em strings devem ser gravados com a ferramenta de escrita de arquivo, não por heredoc.
- Testes da janela sem abrir janela: compilar uma sonda própria com `MainWindow.cpp`, `GanttRenderer.cpp` e `build/libsimcore.a`, e rodar com `QT_QPA_PLATFORM=offscreen`. Se o texto sair ilegível, aponte `QT_QPA_FONTDIR` para uma pasta com fontes `.ttf` (ex.: cópia de `C:\Windows\Fonts\arial*.ttf`).
- O modo `sim_gui.exe --exportar <arquivo> <pasta>` roda sem janela e grava PNG + SVG.

## 3. Leitura obrigatória (nesta ordem) e o que extrair de cada arquivo

| Arquivo | O que extrair |
|---|---|
| `CLAUDE.md` (e conferir que `AGENTS.md` é espelho dele) | Regras inegociáveis: ≤ 19 arquivos em `simulador/` (limite do Moodle: 20), sem zip, núcleo sem Qt, determinismo, snapshot sem ponteiros, renderizador único, A3.3.7, mensagens em português, zero warnings |
| `docs/enunciado.md` | §2 transcrição integral (RG1–RG6, A1–A5, B1–B4); §3 regras de defesa e entrega; §4 respostas Q1–Q15; §5 perguntas em aberto Q-A1..Q-A11 e Q-B1..Q-B15 com o padrão de cada uma |
| `docs/respostas-professor-b.md` | Transcrição das respostas sobre o B (26/11 a 06/12/2026) e as regras R1–R17 |
| `docs/projeto-b-teoria.md` | Teoria do capítulo "Escalonamento de Tempo-Real" (tipos de tarefa, BS, PS, DS, SS, testes de escalonabilidade, multiprocessador) com as páginas citadas |
| `docs/design.md` | Princípios §1, arquitetura, modelo de dados, semântica do tempo §6, escalonador §7, parser §8, histórico/edição §9, Gantt §10, telas §11, ganchos §14 e **as decisões D1–D72** (D31–D72 são do B) |
| `docs/projeto-b-explicacao.md` | Etapas B1–B4: o que foi feito, arquivos e funções, decisões, testes, como explicar na defesa; e a auditoria final |
| `docs/checklist-B.md` e `docs/checklist-A.md` | Itens marcados `[x]` e a evidência alegada de cada um (você vai conferir) |
| `docs/testes.md` | G1–G6, P1–P14, invariantes, fuzz, §7b–§7e (testes do B) |
| `docs/planejamento.md` (roteiro do B) e `docs/fluxo-git.md` | Etapas B0–B6 e o que cada uma prometia; regras de branch |
| `docs/roteiro-teste.md` | Como a janela deve ser testada |
| `simulador/` (todos os arquivos) | O código de verdade: `Model.h`, `Parser.h/.cpp`, `Scheduler.h/.cpp`, `Simulator.h/.cpp`, `GanttRenderer.h/.cpp`, `MainWindow.h/.cpp`, `Dialogs.h`, `main.cpp`, `tests.cpp`, `CMakeLists.txt`, `exemplo_rm.txt`, `exemplo_edf.txt`, `exemplo_b.txt`, `telas_projeto_b.pdf` |
| `docs/telas-b/` | Capturas e HTML que deram origem ao PDF das telas do B |
| `docs/ref/2-Sistemas de Tempo Real - Capitulo 2-full.pdf` | **O capítulo "Escalonamento de Tempo Real" do Moodle (fonte primária do B). Leia inteiro.** A página impressa = página do PDF + 10 (ex.: §2.8.1 começa na p. 49 = página 39 do PDF). Seções: 2.2 modelo de tarefas (periódica, aperiódica, esporádica (Ci, Di, mini), deadline absoluto da esporádica = chegada + Di); 2.3.3 utilização (Ui = Ci/Pi; esporádica Ui = Ci/mini) e o teste ΣUi ≤ m; 2.4 RM, EDF e DM; 2.5 testes por tempo de resposta; **2.6 recursos compartilhados (inversão de prioridades, herança e teto de prioridade)** e 2.7 precedência (base dos objetivos 2 e 3 do enunciado); **2.8 aperiódicas e servidores** (BS, PS, DS, PE citado e não detalhado, SS; Figs. 2.14 a 2.19); **2.8.2** (aperiódica sem prazo = FIFO; com prazo, ordenar pelo prazo; tarefas "firmes" exigem teste de aceitação, [But97]) |
| `docs/ref/servidor/BS.png`, `PS.png`, `DS.png`, `SS.png` | Recortes das Figs. 2.14 (BS), 2.15 (PS), 2.16 (DS) e 2.17 (SS): os Gantts e as curvas de capacidade contra os quais o professor mandou conferir (R12). Abra cada imagem e use-as como resultado esperado na §6.4 |
| `docs/ref/maziero_sistemas_operacionais.pdf` | Livro do Maziero (capítulos 4–7; seção 6.4 = estilo do Gantt, A2.5) |

Antes de testar, confira o estado do Git: `git status`, `git log --oneline -15`, `git diff entrega-B main --stat` (o que mudou depois da tag) e se existem branches abertas.

## 4. Inventário de exigências (monte antes de testar)

Monte uma tabela única com **todas** as exigências, cada uma com: código, texto resumido, fonte, onde está no código, como você vai verificar. Ela vira a base do relatório.

1. **Requisitos gerais RG1–RG6** (valem no A e no B).
2. **Requisitos do A (A1–A5 e subitens)**: continuam valendo no B (Q-B2). Atenção especial ao que o B pode ter quebrado: aperiódicas agora são simuladas (antes eram ignoradas), período negativo deixou de ser erro, o eixo Y e as cores com servidores, o fim da simulação com aperiódicas pendentes.
3. **Requisitos do B**: B1, B1.1, B1.2, B1.3 (incluindo a verificação do intervalo mínimo da esporádica na leitura), B2, B2.1, B2.2, B3 (teste antes de **qualquer** tarefa ser aceita, inclusive as criadas durante a execução e de todos os tipos), B4.
4. **Objetivos 1, 2 e 3 do enunciado.** Os objetivos 2 e 3 (exclusão mútua, inversão de prioridades, inanição, impasse) não têm requisito detalhado e a equipe decidiu não implementar mutex (Q-B1). O capítulo trata o assunto na §2.6 (inversão de prioridades, Protocolo Herança de Prioridade, Protocolo de Prioridade Teto) e na §2.7 (precedência). Avalie o risco dessa decisão para a defesa, o que os ganchos do modelo (`blockReason`, `basePriority`/`effPriority`) permitiriam e prepare a justificativa com base no capítulo.
5. **Teoria do capítulo que o código precisa respeitar** (liste cada uma com a seção): modelo da esporádica (Ci, Di, mini) e prazo absoluto = chegada + Di (§2.2.1); utilização da esporádica = Ci/mini (§2.3.3); RM por período e EDF por prazo absoluto (§2.4); regras de cada servidor (§2.8.1); ordem FIFO/prazo dentro do servidor (§2.8.2); efeito de cada servidor no teste de escalonabilidade (PS como periódica comum; DS **não** é captado pelo teste do RM e tem limite próprio, eq. [19]; SS pode ser substituído por uma periódica (C_SS, P_SS) no teste do RM, eq. [20]).
6. **Regras de entrega e defesa**: compilar ao vivo com CMake; todos os arquivos comentados; PDF com todas as telas, cada elemento e a origem da informação; sem zip; ≤ 20 arquivos; prazo.
7. **Respostas do professor Q1–Q15 e regras R1–R17**, uma linha cada.
8. **Perguntas em aberto Q-A1..Q-A11 e Q-B1..Q-B15**: o padrão adotado, se está isolado em um ponto do código e se tem o comentário `PERGUNTA EM ABERTO Q-xx`.
9. **Decisões D1–D72**: para cada uma, se o código faz exatamente o que a decisão diz.

## 5. Revisão de design, arquitetura e tecnologias

Verifique no código, não só nos documentos:

1. Núcleo (`Model`, `Parser`, `Scheduler`, `Simulator`) sem nenhum include de Qt; `sim_tests` liga só no `simcore`.
2. Determinismo: sem `rand()`, relógio real, ordem de `unordered_map` ou ponteiro como chave; sorteio só por `tieHash`.
3. `SystemSnapshot` copiável, sem ponteiros (só índices), inclusive os campos novos do B (fila de aperiódicas, `servedBy`, capacidade, intervalo do SS, instantes da esporádica).
4. Regras como funções livres; o escalonador continua sendo só política (A4.2): RM, EDF e o FIFO dos testes **não podem saber que servidores existem** (D40). Confira se o mecanismo de servidor ficou no `Simulator`.
5. Renderizador único (tela, PNG, SVG) e exportação sem captura de tela, também com os estilos novos do B4.
6. Mudanças no `Model.h` (contrato) e se estão documentadas.
7. Quantidade de arquivos em `simulador/` versionados: ≤ 19; sem subpastas versionadas; includes planos; nenhum caminho absoluto no código; nenhum código morto ou print de depuração.
8. Comentários (RG6): cabeçalho em todo arquivo com requisitos e decisões; toda função comentada com o quê e o porquê; decisões do B citadas (D31–D64, R1–R17, Q-B*).
9. Mensagens ao usuário em português e com o motivo, inclusive as novas do B (esporádica inválida, teste de escalonabilidade, servidores).

## 6. Testes (a parte mais importante)

Para cada item: o que fez, o comando, a saída e o veredito.

### 6.1 Build e testes existentes
1. Build do zero numa cópia **só com os arquivos versionados** de `simulador/`, numa pasta curta com espaço e acento no nome, seguindo **apenas** o comentário de topo do `CMakeLists.txt`, no `cmd`. Exigir zero warnings.
2. `sim_tests` completo e `--rapido`: número de verificações, falhas e tempo. `--grid`: confira as grades do A contra `docs/testes.md`.
3. `cmake --install build --prefix dist`, copiar a pasta para outro caminho e rodar `--exportar exemplo_b.txt` com o PATH reduzido a `C:\Windows\System32`.

### 6.2 Regressão do Projeto A
1. G1–G6 e P1–P14 continuam passando e com o mesmo significado.
2. `exemplo_rm.txt` e `exemplo_edf.txt`: rodar até o fim e conferir o resultado. No A, o `exemplo_rm` terminava em 67 e o `exemplo_edf` em 58; no B a tarefa 4 do `exemplo_rm` (período 0) passou a ser simulada, então o resultado pode mudar. Explique a diferença e confirme que é a esperada.
3. Um arquivo válido no formato do A não pode falhar (A3.3.7).

### 6.3 Oráculo independente
Escreva, no scratchpad, um simulador próprio e pequeno (Python, por exemplo), **a partir do enunciado, das respostas do professor e do capítulo**, sem copiar a lógica do C++. Compare instante a instante com o motor (crie um pequeno programa que liga em `libsimcore.a` e imprime, por instante, quem executa em cada CPU e os eventos). Faça pelo menos:
1. Periódicas puras (RM e EDF, 1 a 4 CPUs): milhares de sistemas aleatórios com semente fixa; descarte os casos com sorteio, que dependem do hash.
2. Aperiódicas e esporádicas **sem servidor**, concorrendo direto (R1, D35), em RM e EDF.
3. Cada servidor isolado (BS, PS, DS, SS) com 1 CPU, comparando com as regras do capítulo e com R3–R9 e R13–R16.
4. Servidores com várias CPUs e capacidade global (R7, R13): por exemplo, SS com capacidade 5 e duas aperiódicas de duração 3 chegando juntas em 2 CPUs: execução esperada 2 + 2 + 1 e espera da reposição (R8, R14).

Relate o total de sistemas e instantes comparados e cada divergência com o caso mínimo que a reproduz. Uma divergência só é defeito depois de você conferir à mão quem está certo.

### 6.4 Figuras do capítulo (R12)
O professor avisou: "Fiquem atentos na particularidade da implementação de cada servidor, em especial o DS e SS. Vejam os diagramas de gantt nas figuras." Reproduza cada figura no simulador (arquivo de configuração no scratchpad, `--grid`/programa próprio e `--exportar`) e compare **instante a instante** com a imagem em `docs/ref/servidor/` e com o texto do capítulo: quem executa, quando a aperiódica começa e termina, a curva de capacidade e cada reposição. Todas as figuras usam **RM com 1 CPU**.

**Tempos fracionários:** as figuras usam 0,5 e 2,5 u.t. Como o simulador usa ticks inteiros, multiplique **todos** os tempos (ingresso, duração, período, prazo, chegadas) por 2, como o professor sugeriu (03/12: "configurar o tick para metade da unidade"), e divida os resultados por 2 na comparação. Confira antes se o arquivo de exemplo da equipe (cenários B2 em `tests.cpp` e `docs/testes.md` §7c) já faz isso.

| Figura (p. do capítulo) | Tarefas (C, P, D, prioridade RM) | Aperiódicas (chegada, duração) | Resultado esperado no capítulo |
|---|---|---|---|
| 2.14 BS (p. 50) | A (4, 10, 10), B (8, 20, 20) | C (5, 1), D (12, 1) | C e D só executam quando não há periódica pronta: A 0–4, B 4–10, A 10–14, B 14–16, **C 16–17, D 17–18** |
| 2.15 PS (p. 51) | A (4, 10, 10), B (8, 20, 20), PS (C=1, P=5), PS mais prioritário | C (5, 1), D (12, 0,5) | Em t=0 sem pedido, a capacidade vai a 0 e é entregue às periódicas; **C 5–6** (chega junto com a ativação do PS); D chega em 12, o PS já está inativo: espera e executa **15–15,5**; capacidade volta a 1 em 10, 15, 20 e cai a 0 quando não há pedido |
| 2.16 DS (p. 52–53) | Mesmo conjunto, servidor DS (C=1, P=5) mais prioritário (a tabela da figura escreve "PS" por erro tipográfico) | C (5, 1), D (12, 0,5) | Capacidade **preservada** no período: C 5–6; D é atendida **na chegada**, 12–12,5; capacidade volta a 1 em 10 e 15 (sem acumular) |
| 2.17 SS (p. 54–55) | A (1, 5, 5, p=1), B (6, 14, 14, p=3), SS (C=2,5, P=10, p=2, prioridade média) | C (4,5, 1), D (8, 1) | C preempta B em 4,5, é interrompida por A em 5, termina em 6,5; o intervalo ativo vai de 4,5 a 6,5 (um só, apesar da preempção); **reposição de 1 em 14,5** (4,5 + 10); D executa 8–9 (interrompe B), **reposição em 18**; curva: 2,5 → 1,5 → 0,5 → 1,5 em 14,5 → 2,5 em 18 |
| 2.18 SS + RM (p. 57) | A (4, 12, 12), B (4, 20, 20), SS (C=8, P=32, D=10) | C (0, 8), D=10, min=32 | Com RM o SS tem a menor prioridade e **C perde o prazo em 10** |
| 2.19 SS + DM (p. 57) | Mesmo conjunto com Deadline Monotonic | Mesmo | SS mais prioritário, todos os prazos cumpridos, reposição em 32. O simulador não tem DM: registre como fora do escopo, mas verifique se dá para reproduzir a 2.18 |

Para cada figura, diga se o simulador reproduz exatamente; se não, mostre a diferença e decida, com o texto do capítulo e as respostas do professor (R3–R9, R12–R16), se é defeito ou uma adaptação justificada (por exemplo, várias CPUs ou tempo inteiro). Observação: na Fig. 2.17 o intervalo ativo é definido pela prioridade em execução (p_ss ≤ p_s); a equipe generalizou para várias CPUs (R9, D45). Confirme que, com 1 CPU, a generalização dá o mesmo resultado da figura.

### 6.5 Parser do B
Teste, no mínimo:
- aperiódica com e sem prazo;
- esporádica válida (`periodo < 0`, instantes separados por vírgula, relativos ao ingresso);
- **esporádica que viola o intervalo mínimo** (B1.3: verificação na leitura);
- esporádica sem instantes, com instantes fora de ordem, repetidos, negativos, não inteiros, com espaços, com `;` final;
- prazo 0 da esporádica (deve valer |período|, D33);
- ids de servidor: `BS01`, `bs1`, `PS`, `PS1a`, `DSxx`, `SS-1`, servidor com período 0 e com período negativo;
- campos do BS (ignorados com aviso, D42);
- o exemplo do professor (`EDF;2;1` com t01–t05);
- UTF-16, BOM, CRLF, `;` final e linhas em branco continuam funcionando;
- arquivo só com aperiódicas;
- nenhum arquivo que obedeça ao formato pode ser recusado por engano (A3.3.7).

### 6.6 Teste de escalonabilidade (B3)
1. Exemplo do professor: com `EDF;2;1`, t01–t04 aceitas (U ≈ 0,8605) e **t05 recusada** (U ≈ 1,0184 > 1), com mensagem clara.
2. Teto com m CPUs (R10): EDF U ≤ m; RM U ≤ m·n(2^(1/n) − 1). Confira n, a tolerância e o caso de U exatamente igual ao teto.
3. Quem entra em U (D50–D52): periódicas, PS/DS/SS (C/T), BS não, aperiódica não, esporádica com e sem servidor. Avalie se isso atende "avaliação de todos os tipos de tarefas" do B3 e compare com o capítulo:
   - esporádica: Ui = Ci/mini (§2.3.3). Confira se o código usa |período| (o intervalo mínimo) para a esporádica sem servidor;
   - PS: entra como uma periódica (C_PS, P_PS) no teste do RM (p. 51);
   - SS: pode ser substituído por uma periódica (C_SS, P_SS) no teste do RM (p. 55; limite eq. [20]: U_P ≤ ln(2/(U_SS + 1)));
   - **DS: o capítulo diz que o efeito dele "não é captado pelo teste do RM"** e dá outro limite (eq. [19]: U_P ≤ ln((U_DS + 2)/(2·U_DS + 1)), p. 53). Se o código trata o DS como periódica comum (C/T), isso é uma simplificação: decida se é defensável e prepare a resposta;
   - as eqs. [19] e [20] valem para muitas tarefas e 1 CPU; com m CPUs a equipe usa o teto × m (R10).
4. Teste no `AddTask` durante a execução (D54) e o que acontece com tarefas recusadas na carga (aparecem? com que mensagem?).
5. Edições que não reavaliam (D56): avalie o risco para a defesa.

### 6.7 Servidores: casos de borda (motor e janela)
- PS sem pedido na ativação perde a capacidade até a próxima (D43); DS guarda a capacidade no período sem acumular (D44); SS abre e fecha o intervalo ativo e repõe em início + período (D45, R9).
- BS só nas CPUs que sobram; uma aperiódica por CPU (D42, Q-B10).
- Dois servidores do mesmo tipo e de tipos diferentes; quem retira a aperiódica primeiro (D41, Q-B14).
- Aperiódica presa ao servidor até terminar, mesmo sem CPU ou sem capacidade (R5).
- Ordem interna EDF + FIFO (R6, Q-B13) e se a escolha interna é preemptiva (Q-B15): confirme no código e num caso concreto.
- Remover todos os servidores durante a execução: as aperiódicas passam a concorrer direto (R2).
- Fim do servidor (Q-B9, `serverCanFinish`) e fim da simulação com aperiódicas pendentes (D38).
- Perda de prazo de aperiódica e de esporádica; esporádica com ocorrências enfileiradas.
- Edições com servidores (D48): cada uma aceita e recusada com motivo; fuzz de edições.
- Retroceder, avançar e editar no passado com servidores: o histórico refeito é idêntico e determinístico.
- Invariantes do A em todos os casos (nunca pronta com CPU ociosa, as M mais prioritárias executam etc.). Pense em como "pronta" e "ociosa" ficam com a fila de aperiódicas e o BS.

### 6.8 Janela e Gantt (sondas offscreen + imagens)
1. Abra `exemplo_b.txt` e percorra o passo a passo, o modo completo e o fim (Tela 6 + PNG + SVG). Olhe as imagens geradas.
2. B4: servidor executando com hachura na cor dele, aperiódica com borda tracejada, rótulo "A1 (SS01)" no painel de CPUs, legenda com as entradas novas, eventos de capacidade esgotada e reposição do SS.
3. Todas as telas (1 a 6) e todas as caixas de mensagem; tabela de TCBs e painel de estado com os campos do B (capacidade, servidor de cada aperiódica, fila de aperiódicas).
4. Compare cada tela com o `telas_projeto_b.pdf` (a regra de entrega pede todas as telas, cada elemento e a origem da informação).
5. Desempenho: tempo do passo na janela com 100 tarefas e com servidores; exportação de uma simulação longa.

## 7. Documentação e prontidão para a defesa
1. O `checklist-B.md` está honesto? Cada `[x]` tem evidência que você confirmou?
2. `design.md` (D31–D64), `projeto-b-explicacao.md` e `testes.md` batem com o código?
3. `enunciado.md` §5: cada pergunta em aberto tem padrão, ponto único no código e comentário.
4. `CLAUDE.md` e `AGENTS.md` idênticos nas diretrizes.
5. Liste as **20 perguntas mais prováveis do professor sobre o B**, com a resposta curta e o arquivo/função onde mostrar, incluindo as particularidades de DS e SS, a capacidade global, o teste de escalonabilidade com m CPUs, o BS, a ordem dentro do servidor e por que mutex/impasse não foram implementados.
6. Um roteiro de demonstração de 10 minutos para o B com os arquivos de exemplo.

## 8. Relatório final (formato)

1. **Veredito** em uma frase: pronto ou não para a defesa, e por quê.
2. **Tabela de exigências**: código, exigência, evidência (comando, teste ou cálculo), resultado (OK, falha, parcial, não verificado).
3. **Falhas encontradas**, ordenadas por gravidade:
   - **Bloqueio**: pode reprovar ou impedir a demonstração (ex.: arquivo válido recusado, travamento, requisito não atendido).
   - **Alto**: requisito atendido de forma discutível ou contrária a uma resposta do professor.
   - **Médio**: comportamento incorreto em caso de borda.
   - **Baixo**: documentação, comentário, mensagem.
   Cada falha com: caso mínimo que reproduz, saída obtida, saída esperada e a fonte da expectativa.
4. **Decisões que dependem de mim** (conflitos entre resposta do professor e implementação, perguntas em aberto arriscadas), com sua recomendação e o motivo.
5. **O que não foi possível verificar** e por quê.
6. **Plano de correção** proposto, em branches `fix/tema` segundo `docs/fluxo-git.md`, por ordem de prioridade e estimativa de esforço. **Não execute o plano**: espere minha aprovação.
