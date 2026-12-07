# design.md — COMO o simulador é construído (decisões, arquitetura, contratos)

> **Para o Claude Code:** este arquivo define as decisões já tomadas pela equipe. **Não as reabra** sem pedir ao usuário.
> Se algo aqui contradisser `enunciado.md`, o enunciado vence: pare e avise o usuário.
> A coluna "Porquê" de cada decisão é também o roteiro de justificativa para a **defesa oral** (o professor penaliza respostas sem justificativa técnica). Mantenha esses porquês nos comentários do código (RG6).

---

## 1. Visão geral e princípios inegociáveis

Simulador de SO multitarefa preemptivo, de tempo compartilhado, com **N CPUs**, **fila de prontos global**, escalonadores **RM** e **EDF** (Projeto A), gráfico de **Gantt** (tela + imagem exportada), simulação **passo a passo com retroceder/avançar e edição manual**, configuração por **arquivo de texto**. O Projeto B (aperiódicas, esporádicas, servidores, teste de escalonabilidade) será somado depois **no mesmo código**.

Princípios (valem para toda linha de código):

1. **Núcleo sem Qt.** Tudo da simulação é C++17 puro (STL). Qt só existe na camada visual. O núcleo compila e é testado sem janela.
2. **Determinismo total.** Mesma configuração + mesma semente + mesmas edições ⇒ mesmo histórico, bit a bit. Nada de relógio real, `rand()`, ponteiros como chave, ordem de `unordered_map`.
3. **Todo o estado mutável vive em `SystemSnapshot`** (copiável por valor, **sem ponteiros**: referências por índice). O `Simulator` só guarda `history` + `cursor` (mais a `Config` e as edições, para recalcular um instante editado: D21).
4. **Regras são funções livres** sobre o snapshot; **escalonador é função** registrada por nome (A4.2). Nada de "classe-deus".
5. **Um único renderizador** desenha na tela, em PNG e em SVG (A2.4: nunca capturar a tela).
6. **Toda informação de tarefa mora no `Task` (TCB)** (A1.3).
7. **Comentários em português** explicando o quê **e o porquê** (RG6). Identificadores em inglês (convenção do repositório).
8. **Nunca falhar em arquivo válido** (A3.3.7). Na dúvida, aceitar com aviso.

---

## 2. Stack e ferramentas

| Item | Escolha | Porquê |
|---|---|---|
| Linguagem | **C++17** | Já escolhida; STL cobre o núcleo; sem runtime extra (RG5) |
| Interface | **Qt 6 (Widgets + Svg)**, ≥ 6.5 LTS | `QPainter` desenha em widget, `QImage` (PNG) e `QSvgGenerator` (SVG) com o mesmo código (A2.4); `QFileDialog`/`QFile` carregam arquivo de qualquer lugar (A3.3.4); tabelas e docks para o modo depurador (A1.5.1). Biblioteca externa é permitida pelo professor (Q1) |
| Build | **CMake ≥ 3.21** + Ninja ou Make; compiladores MinGW-w64 (g++), MSVC ou g++ no Linux — **detectar o que o usuário tem; não presumir** | O professor exige compilar na defesa com Make/CMake. Makefile é frágil com `moc`, caminhos do Qt e deploy no Windows |
| Biblioteca do núcleo | `simcore` (estática), usada por `sim_tests` e `sim_gui` | Testes sem Qt; separação de camadas |
| Testes | Executável `sim_tests` com macro `CHECK` própria (sem GoogleTest) | Evita dependência extra; cabe em 1 arquivo (`tests.cpp`) |
| Empacotamento | **Qt dinâmico + deploy** (`qt_generate_deploy_app_script` + `cmake --install`, ou `windeployqt`) → pasta `dist/` com `.exe` + DLLs + plugins | **Confirmado pelo professor (Q9):** atende se não precisar instalar o Qt. Ver D26 |
| Runtime do compilador | MinGW: `-static-libgcc -static-libstdc++` (e `libwinpthread` junto) | Evita depender de DLL do MinGW na máquina alvo |
| Versionamento | Git; `main` sempre compila e passa em `sim_tests`; uma branch por fase (`fase-N-tema`) e `fix/tema`, ver `docs/fluxo-git.md`; tag `entrega-A` | Cada um integra sem depender da aprovação do outro, mas lê o que o outro integrou; entrega reproduzível |
| Formato de cada arquivo | UTF-8, **LF** (`.gitattributes`) | Repositório hoje tem CRLF misturado |

Observação prática: o caminho local do usuário contém espaços (`...\UTFPR - Eng. Computacao\...`). Se o `moc`/Ninja/CMake reclamarem de caminho, **clonar em caminho sem espaços** (ex.: `C:\dev\OS-Simulator`).

---

## 3. Repositório: estado atual, alvo e migração

### 3.1 Estado atual (zip de 23/10/2026, 3 commits, só esqueleto)

```
OS-Simulator/
  .gitignore                       <- contém "*.md" (!!) e "build/ "
  simulador-escalonamento-v20261015.pdf
  Project-A/
    Makefile                       <- g++ -std=c++17 -Wall -Wextra -Iinclude; alvo "windows" com mingw -static
    include/core/{CPU,Parser,Scheduler,Simulator,SystemSnapshot,Task}.h
    src/core/{Scheduler,Simulator,Task}.cpp
    src/main.cpp                   <- int main(){return 0;}
  Project-B/CHECKLIST.md           <- checklist do B (a do A foi apagada, mas existe no histórico: 8ba93a4)
```

**Problemas encontrados que precisam ser corrigidos (Fase 0/1):**

| # | Problema | Correção |
|---|---|---|
| 1 | `.gitignore` tem `*.md` ⇒ **todos os `.md` (inclusive estes docs) seriam ignorados** | Remover `*.md`; ignorar só `build/`, `dist/`, binários, `CMakeLists.txt.user` |
| 2 | `Task` é `class` com membros `private` e sem acessores; o commit diz "classes to structs" mas `Task`, `Scheduler`, `Simulator` ainda são classes | `Task` vira `struct` (TCB). Parser e renderizador precisam acessar os campos |
| 3 | `SystemSnapshot` guarda `std::mt19937` (~2,5 KB **por tick** no histórico) | Trocar por `uint64_t seed` + hash sem estado (D14) |
| 4 | `Occurrence` só tem 4 tipos | Estender (ver §5) |
| 5 | `Scheduler` é uma classe com string e switch futuro; viola A4.2 | Trocar por registro de funções (§7) |
| 6 | `Simulator::parseConfig` mistura leitura de arquivo com orquestração | Mover para função livre `parseConfig` em `Parser.h/.cpp` (`Parser.cpp` foi apagado) |
| 7 | Includes `"core/Task.h"` e pastas `include/`, `src/core/` | Achatar em `simulador/` com `#include "Task.h"` (o Moodle não aceita pastas) |
| 8 | Comentários misturam inglês e português | Padronizar em português |
| 9 | Makefile | Substituir por `CMakeLists.txt` (reaproveitar a ideia do `-static` do alvo `windows`) |
| 10 | CRLF/LF misturados | `.gitattributes` com `* text=auto` e normalizar |
| 11 | `std::deque` seria tentador para os `Job` pendentes | **Não usar**: aloca ~512 B por instância e é copiado a cada tick. Usar `std::vector<Job>` |

### 3.2 Estrutura-alvo

```
OS-Simulator/
  .gitignore  .gitattributes  CLAUDE.md
  simulador/                 <- EXATAMENTE o que vai ao Moodle (≤ 19 arquivos; 18 no A, SEM subpastas)
    CMakeLists.txt
    Model.h                  (enums, Task, Job, CPU, Occurrence, SystemSnapshot, Config, Edit)
    Parser.h  Parser.cpp
    Scheduler.h  Scheduler.cpp
    Simulator.h  Simulator.cpp
    GanttRenderer.h  GanttRenderer.cpp
    Dialogs.h
    MainWindow.h  MainWindow.cpp
    main.cpp                 (entrada do Qt)
    tests.cpp                (sim_tests; contém também o executor em texto)
    exemplo_rm.txt  exemplo_edf.txt
    telas_projeto_a.pdf      (gerado na Fase 8)
  docs/                      enunciado.md  design.md  planejamento.md  testes.md
                             checklist-A.md  checklist-B.md  duvidas_projeto_a.txt  simulador-escalonamento-v20261015.pdf
```

**Orçamento: 18 de 20 arquivos** (sobram 2). Regra: se um arquivo crescer demais, dividir por responsabilidade, não por tamanho; se precisar de arquivo novo, antes fundir outro. No B o orçamento aperta: prever fusões (ex.: `Dialogs.h` dentro de `MainWindow.h`) ou pedir autorização por escrito (Q-A1).

### 3.3 Mapa de migração

| Existe | Vira |
|---|---|
| `Task.h`, `CPU.h`, `SystemSnapshot.h` | `Model.h` (mantendo os nomes `Task`, `CPU`, `SystemSnapshot`, `Occurrence`, `OccurrenceType`) |
| `Task.cpp` | apagar (sem lógica) |
| `Parser.h` (`Config`, `ParseResult`) | `Parser.h` + novo `Parser.cpp`; `Config` migra para `Model.h` |
| `Scheduler.h/.cpp` | reescritos como registro de funções |
| `Simulator.h/.cpp` | mantidos como orquestrador; tick/despacho/edição como funções livres |
| `src/main.cpp` | descartar; o executor em texto vive em `tests.cpp`; `main.cpp` novo = entrada do Qt |
| `Makefile` | `CMakeLists.txt` (apagar o Makefile após o CMake funcionar) |
| `Project-B/CHECKLIST.md` | `docs/checklist-B.md` |
| PDF do enunciado | `docs/` |

---

## 4. Decisões de projeto e justificativas

| ID | Assunto | Decisão | Porquê (usar na defesa) |
|---|---|---|---|
| D1 | Estados e filas | `NotArrived`, `Ready`, `Running`, **`Dormant`** (concluiu a ocorrência do período e espera a próxima ativação), **`Suspended`** (impedida: manual no A; mutex/E/S no B), `Terminated`. Filas lógicas: prontos (global), dormentes (ordenada por próxima ativação), suspensos; `Running` é por CPU | O professor (Q3) mandou decidir e justificar: cada fila tem uma semântica. `Dormant` não concorre à CPU até o próximo release; misturar com `Suspended` esconderia o motivo e atrapalharia o B |
| D2 | Desenho dos estados | Como nas figuras da seção 6.4 do Maziero: barras com contorno preto; `Running`: sólido na cor + rótulo `CPUk`; `Ready`: retângulo branco (sem cor); `Suspended`: preto pontilhado; `Dormant`/`NotArrived`/`Terminated`: **nada** (o livro não desenha linha de base) | A2.1 (ausência de cor = pronta; preto + padrão diferente = suspensa) e A2.5 (similar ao livro); "pronta" (retângulo branco) continua distinta de "fora do sistema" (vazio) |
| D3 | Tempo e snapshot | `Tick = long long`. Tick `t` cobre `[t, t+1)`. **`snapshot[k]` = estado do sistema no instante k, após processar o instante k**; descreve o que ocorre em `[k,k+1)`. Ativação, perda de prazo, preempção, sorteio ficam em `x=k`; término em `x=k+1` (aparece em `snapshot[k+1]`) | A2.2 ("momento exato") + alinha com o `SystemSnapshot` já criado (`occurrences` guardadas no snapshot do tick). O Gantt lê uma coluna por snapshot |
| D4 | ID | `std::string` única, sem diferenciar caixa. Eixo Y em **ordem natural por blocos** (`naturalIdLess`): blocos de dígitos comparados pelo valor, blocos de texto sem caixa, número antes de texto, empate pelo texto original. Fora isso o id é livre (qualquer caractere menos `;`) e a comparação de caixa vale também para letras com acento (**D73**) | O B usa `BS01`, `PS02`…; A2.5 exige ordem por ID. A regra "numérico se ambos forem números, senão texto" não é transitiva (2 < 10, 10 < 1A, 1A < 2) e quebraria o `std::sort`; por blocos dá o mesmo resultado para ids só numéricos |
| D5 | Ocorrência (job) | `Task.jobs` é `std::vector<Job>` (frente = ocorrência corrente). Se o próximo período chega antes de a anterior terminar, a ativação é **enfileirada**, não descartada | A3.3: a tarefa que perde o prazo continua executando; descartar ativações esconderia a sobrecarga |
| D6 | Fim | Cada periódica libera exatamente 10 ocorrências (`PERIODIC_ACTIVATION_LIMIT`) e termina quando as 10 concluem; simulação acaba quando todas as não ignoradas estão `Terminated` | A4.4 |
| D7 | Fora do escopo do A | `periodo == 0` (aperiódica): **carregada, marcada `ignored`, não simulada, listada no relatório de carga como aviso**. `periodo < 0`: **erro do arquivo** no A (Q10). ID `BSxx/PSxx/DSxx/SSxx` com `periodo > 0`: **tarefa periódica comum** no A, sem política de servidor (Q12) | A4.4 + A3.3 ("valores menores que zero representam erros no arquivo") + respostas Q10 e Q12. No B: `ignored` deixa de valer para aperiódicas, `periodo < 0` vira esporádica (B1.3) e o prefixo do ID liga a política de servidor (B2). **Feito na Etapa B1: ver D31–D38** |
| D8 | Prazo | Relativo à ativação; absoluto = `release + prazo`. Campo vazio ou 0 ⇒ `prazo = período`. Prazo > período: aceito com aviso | A3.2 (padrões) |
| D9 | Perda de prazo | Detectada no instante `absDeadline` se `remaining > 0`, **uma vez por ocorrência**; a ocorrência continua | A3.3. Quem termina exatamente em `absDeadline` não perde (término é processado antes) |
| D10 | Multiprocessador | **Escalonamento global**, fila única. A cada instante escolhem-se as M melhores (M = nº de CPUs). Quem já executa e foi escolhido **permanece na mesma CPU**; novos vão para CPU livre, preferindo a última usada | A1.2 (fila global, sem ociosidade); minimiza trocas de contexto e migrações |
| D11 | CPU sem tarefa | Fica **desligada**; contam-se ticks desligados por CPU (painel + hachura cinza no Gantt). Custo de troca de contexto = 0 (documentado) | A1.2 |
| D12 | Limite N de CPUs | `MAX_CPUS = 64` (uma constante) | Servidores comuns chegam a 64 núcleos por socket; acima disso o Gantt por CPU perde legibilidade; o histórico cresce com ticks × (tarefas + CPUs). Justificativa técnica exigida em Q6 |
| D13 | Quantum | Lido, validado (inteiro de 0 a 10⁶; 0 = sem fatia de tempo), guardado, exibido; RM e EDF ignoram; `CPU.quantumUsed` é mantido para algoritmos futuros | Q4: específico de cada escalonador. Aceitar 0 (revisto na Fase 7): RM e EDF não usam o campo, e recusar 0 barraria um arquivo válido (A3.3.7) |
| D14 | Desempate (A4.3) | Ordem: (1) estava `Running` antes do escalonamento; (2) menor prazo **absoluto** da ocorrência corrente; (3) menor ingresso; (4) menor duração; (5) **sorteio determinístico** `tieHash(seed, tick, taskIndex)` (splitmix64), sem estado, feito pelo `Simulator` sobre os grupos de empate que o escalonador devolve (§7). Ícone de dado em `x=k` na tarefa escolhida. Só se emite o ícone quando o sorteio realmente decide algo (`|grupo empatado| > slotsLeft`). (2) confirmado pelo professor (Q11) | Sem estado ⇒ retroceder/avançar e re-simular após edição reproduzem o mesmo sorteio; evita guardar `mt19937` (~2,5 KB) em cada snapshot; `std::uniform_int_distribution` não é portável entre compiladores |
| D15 | Edição no passado | Editar no passo `k` descarta `history[k+1..]` e segue da nova linha do tempo; ícone "edição manual" em `x=k` | Causalidade: o futuro antigo deixou de valer |
| D16 | Histórico | 1 snapshot completo por tick, em memória; sem threads | A1.5.2; sem threads não há corrida e o determinismo é trivial |
| D17 | Cores | Hex RGB de 6 dígitos (tolera `#`, caixa livre); fora disso é erro. Cor ausente ⇒ paleta automática. Cor repetida, escura demais (quase preta) ou clara demais (quase branca) ⇒ **aviso**, e a tarefa recebe a próxima cor livre da paleta (ideia do Arthur) | A2.1 exige uma cor diferente por tarefa, reserva o preto para "suspensa" e usa a ausência de cor para "pronta" (uma barra branca no fundo branco pareceria pronta): trocar a cor garante isso sem barrar um arquivo válido |
| D18 | Erros de arquivo | **Fatal** (nada é carregado; mostra arquivo, linha, campo, valor, motivo) vs **aviso** (carrega e informa). Tolera espaços, linhas vazias, CRLF/LF, BOM UTF-8, UTF-16 e ANSI do Bloco de Notas (convertidos, com aviso), `;` final opcional, campos opcionais ausentes | A3.3.3, A3.3.6, A3.3.7 |
| D19 | Erro de redação do enunciado | A2.3 cita "requisito 1.4"; implementar o **1.5** | O conteúdo é sobre os modos de execução |
| D20 | Código único A+B | Uma só árvore; entrega do A = tag `entrega-A`; B continua dali. Sem `Project-A/` e `Project-B/` | O B complementa o A; duas pastas geram divergência |
| D21 | Estado e `Simulator` | `SystemSnapshot` carrega todo o estado; `Simulator` guarda `history` + `cursor` + validação (e, para a edição, a `Config` carregada e as edições feitas em cada instante, §9); ativação, despacho, perda de prazo, conclusão e edição são funções livres | Snapshot = cópia; retroceder = mexer no cursor; cada regra testável isolada |
| D22 | Build | CMake com `simcore` + `sim_tests` + `sim_gui` | Ver §2 |
| D23 | Layout de entrega | `simulador/` plano, ≤ 19 arquivos (18 no A; 19 no B com o `exemplo_b.txt`), sem subpastas, includes planos | Moodle não aceita pastas nem zip; o que compila no Git é o que o professor recebe |
| D24 | Nomes | Manter os do repositório: `Task`, `CPU`, `SystemSnapshot`, `Occurrence`; PascalCase, `.h/.cpp`; `Model.h` reúne as structs | Menos arquivos; respeita o trabalho já feito |
| D25 | Ordem de trabalho | Núcleo primeiro; em paralelo apenas o teste de Qt standalone e o renderizador sobre dados falsos | O maior risco técnico (empacotar Qt) independe do motor; o `SystemSnapshot` precisa nascer pensando no que o Gantt consome |
| D26 | Standalone | **Opção A: Qt dinâmico + deploy** (pasta com `.exe`+DLLs+plugins). Testar em VM/máquina sem Qt e com `PATH` mínimo | Resposta do professor (Q9). Qt estático foi descartado: compilar Qt é lento e não traz ganho agora |
| D27 | Idioma | Comentários em português; identificadores em inglês; mensagens ao usuário em português | Defesa em português; convenção do repo |
| D28 | Semântica da edição | Edição no instante `k` é aplicada **depois** de conclusões/ativações/perdas de prazo do instante e **antes** do escalonador; reexecuta o instante a partir de `history[k-1]` | O escalonador já enxerga o estado editado; preserva determinismo |
| D29 | Parser fora do `Simulator` | `ParseResult parseConfig(const std::string&)` é função livre; a GUI lê o arquivo com `QFile` e passa o texto | Núcleo sem I/O de arquivo; testes passam strings; `QFile` aceita qualquer caminho/pendrive/Unicode (A3.3.4) |
| D30 | `lista_eventos` | Campo = **tudo depois do 6º `;`** (sem o `;` final), guardado cru em `Task.rawEvents`; como todo campo, cada pedaço entre `;` é aparado (`a; b` vira `a;b`) | O formato dos eventos só é definido no B; não quebrar se contiverem `;`. Aparar segue o A3.3.6 (espaços não são erro) |
| D31 | Esporádica no parser (B1) | `periodo < 0` ⇒ `TaskKind::Sporadic`, `period` guardado com o sinal. `lista_eventos` = instantes separados por **vírgula**, inteiros `0..10⁹`, relativos ao ingresso, em `Task.sporadicOffsets` (vetor sem limite; `rawEvents` continua cru). Itens vazios (`0,,5`, vírgula final) são ignorados. **Fora de ordem: ordena com aviso.** Dois consecutivos (já ordenados) a menos de `|periodo|` ⇒ ~~erro~~ **aviso** com linha, tarefa, os dois instantes, a distância e o mínimo (igual ao mínimo é válido), e a esporádica fica ignorada (**alterado pela D70**). **Lista vazia: carrega, `ignored`, com aviso** | B1.3 pede a verificação do tempo mínimo; o A3.3.6 pede o motivo. Ordenar não muda o significado de "pronta em ingresso + instante" e, na dúvida, o arquivo carrega (A3.3.7). Sem instantes a tarefa nunca seria ativada: inventar uma ativação seria pior que ignorar com aviso |
| D32 | Aperiódica (B1) | `periodo = 0` ⇒ `TaskKind::Aperiodic`, **simulada** (deixa de ser `ignored`), o 0 fica no TCB. Uma ativação, no ingresso (`activationLimit = 1`); conclui ⇒ `Termination` + `TaskFinished` (Q5: "terminou e será excluída"). **Prazo 0/vazio = sem prazo** (`Job.absDeadline = NO_DEADLINE`, nunca há perda); prazo > 0 ⇒ absoluto = ingresso + prazo | B1.2. Diferente do D8 das periódicas (prazo 0 = período): a aperiódica não tem período, e na teoria de tempo real ela tem prazo brando ou nenhum. Trocar por duração forçaria perdas falsas |
| D33 | Esporádica no motor (B1) | Uma ocorrência por instante, em `ingresso + instante_k` (`firstRelease`, `nextReleaseAfter`); `activationLimit = nº de instantes`; entre ocorrências fica `Dormant`. **Prazo 0/vazio = `|periodo|`**, com aviso | B1.3 ("criada em 10, instante 5 ⇒ pronta em 15"). O intervalo mínimo faz para a esporádica o papel do período no D8 |
| D34 | Fila de aperiódicas (B1) | `SystemSnapshot.aperiodicQueue` (índices), recalculada no despacho como a `readyQueue`. **Só é usada com servidor no sistema** (`hasServer`); aí a aperiódica/esporádica pronta fica nela e não disputa a CPU. Ordem: **prazo absoluto (EDF); sem prazo (`NO_DEADLINE`) no fim, em FIFO por ativação**; empate final por índice | B1.1 e B2.2 (servidores tiram daqui com retirada exclusiva: gancho do B2). Ordem pela resposta do professor sobre a §2.8.2: FIFO sem prazo, EDF com prazo. Uma só chave `(absDeadline, release, índice)` cobre os dois casos |
| D35 | Aperiódica sem servidor (B1) | Sem nenhum servidor, aperiódicas/esporádicas entram na **fila de prontos comum** e disputam a CPU pelo escalonador atual, com o desempate do A4.3. EDF: chave = prazo absoluto (sem prazo ⇒ última). **RM: chave = prazo relativo; sem prazo ⇒ menor prioridade** (`rmKey`, `// PERGUNTA EM ABERTO Q-B4`); a esporádica usa `|periodo|` (**alterado pela D67**). O parser avisa | Resposta do professor no canal da turma (26/11/2026): "Se não tiver nenhum servidor, as tarefas aperiódicas concorrem com as periódicas diretamente". O RM precisa de um "período": o prazo relativo é a ordenação mais próxima (deadline monotonic) e não inventa valor. **Substitui** o "Background implícito" que a equipe tinha planejado antes dessa resposta |
| D36 | Edição com aperiódicas (B1) | `AddTask` aceita aperiódica/esporádica (validada pelo parser, inclusive o intervalo mínimo). `ActivateNow` e `SetPeriod` são **recusados** para aperiódica/esporádica. `SetArrival` na esporádica desloca todos os instantes (são relativos) | As ativações vêm do arquivo (B1.2, B1.3); antecipar uma esporádica poderia violar o intervalo mínimo, e mudar o período mudaria o tipo da tarefa |
| D37 | Servidor no id (B1) | Id `BS`/`PS`/`DS`/`SS` + número inteiro (sem diferenciar caixa) **com período > 0** ⇒ `Task.server` preenchido (`serverTypeFromId`), com aviso. Até a Etapa B2 executa como periódica comum (como na Q12); a única consequência no B1 é mandar as aperiódicas para a fila de aperiódicas | B2 define o servidor como tarefa periódica com o tipo no id. A resposta de 26/11 depende de "haver servidor", então a detecção precisa existir já no B1 |
| D38 | Fim com aperiódicas esperando (B1) | `stalled` conta como parada também a aperiódica pronta na fila de aperiódicas (com servidor), com todas as ativações feitas e sem prazo a registrar; `runToEnd` para com mensagem que separa suspensas e aperiódicas esperando servidor | No B1 nenhum servidor atende a fila: sem isso `runToEnd` andaria até o teto de memória. Gancho do B2: quando os servidores existirem, só conta como parada se nenhum servidor puder atendê-la |
| D39 | Servidor no modelo (B2) | O servidor continua `kind = Periodic`, com o tipo em `Task.server` (`isServer`, `usesBudget`). A aperiódica retirada guarda o índice do servidor em `Task.servedBy` (-1 = livre). A **CPU executa a aperiódica** (`cpus[c].taskIndex` = aperiódica) e o servidor fica `Running` **sem CPU própria** (`cpu = -1`) enquanto pelo menos uma aperiódica dele executa. Capacidade restante em `Task.serverBudget`; o SS guarda também `ssIntervalStart`, `ssConsumed` e `ssReplenishments` | O professor: "cada CPU só pode rodar uma tarefa" e a capacidade é global (R7): um servidor com duas aperiódicas usa duas CPUs, então ele não cabe em `Task.cpu` (um só inteiro). Assim o snapshot diz, por CPU e por tick, "o servidor X executa a aperiódica Y" (`cpus[c].taskIndex` + `servedBy`), que é o que o Gantt do B4 precisa, sem ponteiros e copiável |
| D40 | Capacidade global e seleção (B2) | Para o escalonador, PS/DS/SS são candidatas comuns (uma entrada, prioridade RM pelo período ou EDF pelo prazo da ativação, R4). No `chooseTasks`, um servidor com k aperiódicas executáveis e capacidade c ocupa **até min(k, c) CPUs** na prioridade dele (struct `Slot`: tarefa, servidor, sorteio). As k vêm na ordem R6 (presas a ele e livres juntas). Cada CPU consome 1 de capacidade por tick em `runOneTick` | R7 e R8 (Q-B6 decidida: vale para PS, DS e SS). Fazer isso no mecanismo (Simulator) e não na política mantém RM, EDF e o FIFO de teste intactos (A4.2): o escalonador nem sabe que existe servidor |
| D41 | Retirada exclusiva com vários servidores (B2.2) | A aperiódica livre é retirada **no despacho**, pelo servidor despachado primeiro **na ordem do escalonador** (grupo a grupo; empate no mesmo grupo segue o sorteio do A4.3); o BS vem por último, por índice. Retirada = `servedBy` preenchido: sai da `aperiodicQueue` e só esse servidor a executa até concluir a ocorrência, mesmo sem CPU ou sem capacidade (R5) | Retirar na chegada faria um servidor de baixa prioridade (ou sem capacidade) prender uma aperiódica que outro poderia atender já. No despacho, quem retira é quem vai executar agora. A ordem do escalonador é determinística e fácil de defender |
| D42 | Background Server (B2) | Como no capítulo (R3): **sem capacidade nem ativações** (sem ocorrências, sem `Arrival` por período); não é candidato do escalonador (`isCandidate` o exclui) e ocupa só as CPUs que sobraram depois de todas as candidatas, uma aperiódica por CPU (**Q-B10**). Entra no ingresso (um `Arrival`). `duracao`/`periodo`/`prazo` dele são ignorados, com um único aviso do parser (`ServerBackground`; os avisos de prazo padrão e de prazo/duração maiores que o período não saem para o BS desde a revisão de 06/12/2026, porque contradiziam esse aviso), e as edições desses campos são recusadas | Resposta 1 do professor: "seguir exatamente o que diz no capítulo" (BS executa quando a fila de prontos das periódicas está vazia). Com várias CPUs, "fila vazia" vira "CPU que ninguém quis"; uma aperiódica por CPU segue a regra "cada CPU roda uma tarefa" (R7) |
| D43 | Polling Server (B2) | Capacidade = C em cada ativação. Em **todo instante**, depois das chegadas, se não há pedido pendente (presa a ele ou livre na fila), a capacidade vai a 0 até a próxima ativação | Capítulo: na ativação sem pedido, o PS "se suspende" e entrega a capacidade; quando a fila esvazia, a sobra é perdida (D consome 0,5 de 1). Verificar depois das chegadas do instante reproduz a Fig. 2.15 (C chega junto com a ativação em 5 e é atendida) |
| D44 | Deferrable Server (B2) | Capacidade volta a C em cada ativação (**sem acumular**) e é preservada no resto do período; atende na hora em que a aperiódica chega, se tiver capacidade e a prioridade permitir | Capítulo §2.8.1 e Fig. 2.16 (D chega em 12 e preempta A) |
| D45 | Sporadic Server (B2) | **Abertura e fechamento substituídos pela D66** (regra do capítulo pela prioridade). Texto original: intervalo ativo pela R9: **abre** no instante em que há pedido pendente e capacidade; **fecha** quando acabam os pedidos ou a capacidade, agendando `(início + T_s, consumido)` se consumiu algo. Ordem no instante: fecha → aplica as reposições que vencem → abre. Reposição limitada a C. Preempção por tarefa mais prioritária não fecha o intervalo | Esclarecimento do professor sobre o SS (R9) e exemplo dele (5 + 10 = 15). Fechar antes de repor faz o esgotamento num instante encerrar o intervalo mesmo que uma reposição chegue no mesmo instante (são dois intervalos, como no texto). Com a R9 a regra é igual à "início do consumo" nos exemplos do capítulo (4,5 e 8) |
| D46 | Servidor no motor (B2) | PS/DS/SS: cada ativação **substitui** a ocorrência anterior (não há fila de ocorrências), gera `Arrival` (reposição; no SS só no ingresso, **D72**) e serve só para o período e o prazo do EDF; não há `Termination` por período nem **perda de prazo** do servidor. Estados: `Ready` = tem capacidade e aperiódica executável mas está sem CPU; `Running` = executa por meio de ≥ 1 aperiódica; `Dormant` = ocioso (sem pedido ou sem capacidade) | O servidor não tem execução própria a cumprir: o "prazo" dele só ordena o EDF (R4). `Dormant` já significa "não disputa CPU até algo mudar" (D1); para o servidor, o que muda é chegar aperiódica ou voltar capacidade |
| D47 | Fim do servidor (B2) | **PERGUNTA EM ABERTO Q-B9**, ponto único `serverCanFinish`: o servidor termina depois de **≥ 10 ativações** (o BS não tem ativações) **e** sem aperiódica/esporádica pendente ou futura que possa atender (livre ou presa a ele). PS/DS/SS só terminam numa fronteira de período; o BS a qualquer instante. `hasServer` ignora servidor terminado: se o usuário remove todos, as aperiódicas pendentes concorrem direto (R2) | A4.4 manda a periódica terminar após 10 ativações, mas parar o servidor aí deixaria aperiódica sem atendimento (pendência apontada no B1) |
| D48 | Edição e parada com servidores (B2) | Recusados com motivo: `SetRemaining` e `ActivateNow` em servidor; `SetDuration`/`SetPeriod`/`SetDeadline` no BS. `SetDuration` em PS/DS/SS muda C e corta a capacidade restante ao novo C. `Remove`/`ForceFinish` de servidor solta as aperiódicas presas. `stalled` (antes `waitsIndefinitely`) passa a reconhecer servidor e aperiódica que só esperam uma tarefa suspensa | A3.4: modificação sem sentido é recusada com o motivo. Sem soltar as presas, remover um servidor deixaria aperiódica presa a um servidor morto; sem a nova `stalled`, um servidor suspenso com aperiódica presa faria `runToEnd` andar até o teto de memória |
| D49 | Teste de escalonabilidade na carga (B3) | `parseConfig` testa cada tarefa **na ordem do arquivo**, logo depois de lê-la, contra a utilização das já aceitas (`admitTask` → `admit`, `Scheduler.h`). A recusada **não é erro**: fica em `config.tasks` com `ignored = true` e `ignoredReason` = a mensagem do teste, e gera o aviso `TaskRefused` com a linha; as demais seguem | B3: "antes de qualquer tarefa ser aceita". Tarefa a tarefa é a leitura literal do requisito e dá um resultado previsível (a recusada é sempre a que estoura o teto). Não é falha de carregamento (A3.3.7): o arquivo obedece ao formato. `ignored` já existia para "carregada e não simulada" (D31), então a interface (Tela 2, tabela, Gantt) mostra a recusa sem tela nova |
| D50 | Quem entra em U (B3) | Periódica: C/T. PS/DS/SS: C_s/T_s (`duration`/`period`); no RM o DS vai para o teto, eq. [19] (**D68**). **BS: não entra** (R3). Esporádica: **com servidor** no conjunto, não entra (é atendida pela capacidade dos servidores, B1.1); **sem servidor**, concorre direto (R1) e entra como C/\|periodo\|. "Servidor no conjunto" = já aceito ou a própria candidata; um servidor que entra depois tira a parcela das esporádicas (struct `Utilization`, somas separadas). O prazo não muda a parcela (U = C/T mesmo com D < T) | Capítulo: BS não entra (p. 50); PS e SS como periódicas (C_s, T_s) (p. 51 e 55); esporádica como periódica de período `min` (p. 21). Somar a esporádica **e** o servidor que a executa contaria a mesma banda duas vezes. R10 fala só de teto de utilização, por isso o prazo fica fora. Somas separadas deixam cada tarefa O(1): o teste do parser com 100 000 tarefas continua rápido |
| D51 | Aperiódica no teste (B3) | **PERGUNTA EM ABERTO Q-B11**, ponto único `Utilization::add`: a aperiódica é **avaliada** (passa por `admit`, a mensagem diz por que não soma) e **aceita**: não entra em U | O capítulo não traz teste de aceitação de aperiódica (remete a [But97]). Sem servidor, ela tem uma execução só, sem utilização de longo prazo; com servidor, quem a executa é a capacidade do servidor, que já passou pelo teste |
| D52 | n da fórmula do RM (B3) | n = nº de tarefas cuja parcela entra em U (periódicas, PS/DS/SS e esporádicas sem servidor), **incluindo a candidata**. BS, aperiódicas e esporádicas com servidor não contam | A fórmula de Liu & Layland é sobre as tarefas que disputam o processador com carga periódica; quem não soma nada a U não é "tarefa da fórmula". O PS do capítulo entra como (n+1)-ésima tarefa (p. 51) |
| D53 | Teto do teste (B3) | `utilizationCeiling`: **EDF → m**; **RM → m·n(2^(1/n) − 1)**; qualquer outro algoritmo do registro (ex.: o FIFO dos testes) → **m**. Comparação com tolerância 10⁻⁹: U igual ao teto é aceito | R10 ("nr de CPUs como multiplicador do teto"). O capítulo não dá teto para outros algoritmos; U ≤ m é a condição geral de multiprocessador da p. 21, a mais simples de defender. A tolerância evita recusar por arredondamento (ex.: EDF com U = 1 exato) |
| D54 | Teste no `AddTask` (B3) | `applyEditTo` testa a tarefa nova contra `systemUtilization(s.tasks)` (simuladas e **não terminadas**), com o algoritmo e o nº de CPUs do instante. Recusada: `EditResult` com a mensagem do teste, nada muda. Aceita: a mesma conta volta como aviso (`ok = true`) | B3: "incluindo ... tarefas criadas durante a execução". Tarefa terminada ou removida não ocupa mais CPU. Mostrar a conta também na aceitação é o registro da avaliação sem tela nova |
| D55 | Quando recusar (B3) | **Generalizada pela D68** (excesso sobre o teto, por causa do DS no RM). Texto original: recusa só a tarefa que **aumenta U** e deixa U **acima do teto**. Quem não aumenta U (aperiódica, BS, esporádica com servidor, servidor que tira a parcela das esporádicas) é sempre aceito | Uma tarefa que não aumenta U não piora o sistema no critério do teste. Só faz diferença se o sistema já estiver acima do teto por uma edição que não reavalia (D56) |
| D56 | Edições que não reavaliam (B3) | `SetDuration`, `SetPeriod`, `SetDeadline`, `SetCpuCount`, `SetAlgorithm`, `Resume` e as demais **não** passam pelo teste e não expulsam tarefas já aceitas | O B3 fala em "antes de qualquer tarefa ser aceita": é um teste de admissão. Reavaliar e retirar tarefas em edições seria uma funcionalidade a mais, que o enunciado não pede (escopo mínimo); a edição manual já é o modo de forçar situações de sobrecarga |
| D57 | Mensagem do teste (B3) | Uma frase com algoritmo, m, n, a parcela da tarefa (com a conta ou o motivo de não somar), U antes, U com a tarefa, o sinal (≤ ou >) e a fórmula do teto com os números (4 casas, vírgula decimal, sem depender do locale). Aparece no aviso da carga, em `ignoredReason` (tabela e diálogo de carga) e no `EditResult`. O painel de utilização da Tela 1 passou a usar as mesmas funções (`systemUtilization`, `utilizationCeiling`) | A5 e checklist: recusa reportada com o motivo. Usar as mesmas funções no painel impede que ele mostre um U diferente do que o teste usou (antes contava o BS e dizia "nenhuma tarefa é recusada") |
| D58 | `readConfig` (B3) | `parser::readConfig` = mesma leitura de `parseConfig`, **sem** o teste. Uso interno: o `AddTask` valida os campos da tarefa nova com ela (o teste dele é contra o estado atual, D54), e os testes do motor (G1–G6, figuras do capítulo, fuzz) montam o sistema com ela. A interface só usa `parseConfig`: o usuário não tem como pular o teste | Os cenários dourados do A e do B2 perdem prazo ou passam do teto **de propósito** (G2: RM com U = 0,9714 > 0,8284). Mudar o comportamento do B por causa deles seria errado; montar o cenário sem o teste mantém os resultados calculados à mão. O teste tem os próprios cenários (B3-1 a B3-8) |
| D59 | Servidor executando no Gantt (B4) | Na linha do servidor, nos instantes em que ele está `Running` (atende ≥ 1 aperiódica, D39): fundo branco com **hachura diagonal "\" na cor do servidor** (linhas de 2 px a cada 5 px) e contorno preto; **sem rótulo de CPU**, porque ele não tem CPU própria e pode estar em várias (R7): a CPU aparece na linha de cada aperiódica atendida | B4 sugere "padrão de preenchimento diferente de sólido". A cor continua a do servidor (A2.1: cada tarefa tem a sua cor); o sentido "\" e a cor o separam da CPU desligada (hachura "/" cinza fina, D11). Desenhada linha a linha, como os pontos, para sair igual no PNG e no SVG |
| D60 | Aperiódica/esporádica executando no Gantt (B4) | Cor sólida da tarefa + `CPUk` (como a periódica) + **borda grossa (2,4 px) tracejada preta sobre branco**; vale **com ou sem servidor** no sistema | B4 sugere "borda diferente em espessura ou padrão". O preenchimento sólido mantém o A2.1 (executando = cor da tarefa) e a distingue do servidor (hachura) e da suspensa (pontos pretos). O B4 fala de "aperiódicas/esporádicas executando", sem condicionar ao servidor: o estilo depende do tipo da tarefa, o que é mais simples de ler e de explicar. O branco por baixo dos traços mantém o padrão visível em cores escuras |
| D61 | Demais estados no B (B4) | Pronta (branco), suspensa (preto pontilhado) e fora do sistema (nada) ficam **iguais ao A** para servidores e aperiódicas: servidor `Ready` = branco; aperiódica presa a servidor sem capacidade = `Ready` = branco | O B4 só pede distinguir a **execução**. Um segundo desenho para "pronta" criaria dois significados para o mesmo estado; o A2.1 continua valendo |
| D62 | Painel de CPUs com servidor (B4, RG3) | A CPU mostra a aperiódica que executa (D39) no mesmo estilo da linha dela (borda tracejada) com o rótulo **"A1 (SS01)"** se couber; senão "A1"; senão nada (como no A). Um novo trecho começa se mudar a tarefa ou o servidor | RG3: deve ficar claro qual tarefa está em cada CPU. O nome do servidor aproveita o rótulo que já existia, sem elemento novo; quando não cabe, o mesmo instante na linha do servidor está hachurado |
| D63 | Regra "estado → estilo" (B4) | Função pura `ganttCellOf(const Task&)` + `enum class GanttCell` no `Model.h` (substituem o `Cell`/`cellOf` locais do `GanttRenderer.cpp`); testada em `testGanttCells` | O `sim_tests` não usa Qt; com a regra no núcleo, "quem recebe qual desenho" é testado sem infraestrutura de teste de imagem. O desenho de cada estilo continua em `drawBar` |
| D64 | Legenda (B4, RG3) | Duas entradas novas, logo depois de "Executando": "Servidor executando (hachura na cor do servidor)" e "Aperiódica/esporádica executando (borda tracejada; nas CPUs: tarefa (servidor))". **Sempre presentes**, mesmo sem servidor no arquivo | RG3 exige legenda dos elementos gráficos. A legenda é uma só (`paintLegend`) para a tela, o PNG e o SVG (A2.4); deixá-la fixa evita que a tela mude de altura conforme o arquivo |
| D65 | Eventos de capacidade dos servidores (RG3, auditoria final do B) | Dois tipos novos de ocorrência, com ícone e legenda: **capacidade esgotada** (PS/DS/SS gastou a última unidade executando aperiódicas; registrada no instante em que a capacidade passa a valer 0, em `runOneTick`) e **reposição de capacidade do SS** (em `updateServers`, quando vence uma reposição; a nota diz quanto voltou). PS e DS repõem na ativação, que já tem a seta de chegada: sem ícone de reposição. A perda da sobra do PS sem pedido pendente **não** é esgotamento (nada foi executado) | RG3: "todos os eventos importantes/relevantes … elemento gráfico distinto para cada tipo de evento". Os dois são os eventos que o professor descreve no exemplo do SS ("no instante 10 toda a capacidade do SS foi exaurida"; "no instante 15, o SS recupera as 5 u.t."), e a reposição do SS acontece fora da ativação: sem ícone próprio, o Gantt não mostrava quando a capacidade voltava (só a seta de ativação, que no SS não repõe nada) |
| D66 | Intervalo ativo do SS em m CPUs (B2, revisão de 06/12/2026) | **Substitui a regra de abertura/fechamento da D45.** O SS está **ativo** se executa ou se **todas** as CPUs executam tarefas de prioridade **maior ou igual** à dele. A prioridade vem do próprio escalonador, rodado numa cópia do snapshot com o SS em `Ready` (ranking dos grupos); uma aperiódica conta com a prioridade do servidor que a atende e o BS conta como a menor. O intervalo **abre** quando o SS fica ativo com capacidade > 0 e **fecha** quando ele deixa de estar ativo (ou, em `runOneTick`, quando a capacidade chega a 0), agendando `(início + T_s, consumido)` se consumiu algo. Calculado depois do despacho (`updateSporadicIntervals`). Com 1 CPU é exatamente a regra do capítulo | Capítulo: "p_i está ativo quando p_i ≤ p_s" (p_s = prioridade de quem executa). A regra anterior ("pedido pendente e capacidade", R9) diverge dela quando uma tarefa mais prioritária ocupa a CPU antes do pedido chegar: a revisão achou um caso com 1 CPU em que a reposição saía em 11 e o capítulo dá 10. Pedido pendente + capacidade sempre implica ativo, então a R9 e o exemplo do professor (5 + 10 = 15) continuam valendo; conferido contra um simulador independente (1 975 sistemas, 0 divergências) |
| D67 | Chave RM da esporádica sem servidor (B1, revisão) | No RM sem servidor, a esporádica usa o intervalo mínimo `\|periodo\|` como "período" (`rmKey`); a aperiódica continua com o prazo relativo (sem prazo = menor prioridade, D35). Altera a D35 para a esporádica | O capítulo trata a esporádica como periódica de período igual ao intervalo mínimo, e o teste do B3 (D50) já usa C/\|periodo\|: usar o prazo no escalonador e o \|periodo\| no teste seria incoerente. Continua no ponto único da Q-B4 |
| D68 | Deferrable Server no teste do RM (B3, revisão) | No **RM**, o DS **não entra em U**: entra no **teto**, pela eq. [19] do capítulo, U_P ≤ m·ln((U_DS + 2)/(2·U_DS + 1)), com U_DS = soma dos C_s/T_s dos DS. Sem DS, ou no EDF, nada muda (DS conta C_s/T_s em U). `Utilization` guarda `dsSum`/`dsCount`; `load(alg)` e `ceiling(alg, m)` dão U e o teto usados pelo teste e pelo painel. Recusa (substitui a D55): a tarefa é recusada se o sistema fica acima do teto **e** o excesso sobre o teto aumenta (`depois − teto_depois > antes − teto_antes`) | O capítulo diz que o DS "não é captado pelo teste do RM" (ele pode executar duas vezes seguidas na virada do período) e dá a eq. [19] para esse caso; multiplicar por m segue a R10 (teto × nº de CPUs). Com o DS no teto, uma tarefa pode piorar o sistema sem aumentar U (o DS baixa o teto): comparar o excesso cobre os dois casos e, sem DS, é igual ao critério antigo |
| D69 | Aperiódica presa a um servidor parado (B2.2, revisão) | O painel de estado ganha a linha **"Presas a um servidor, esperando"** logo abaixo da fila de aperiódicas, com o motivo: "A2 (PS01 sem capacidade)" ou "(… sem CPU)". O detalhe da tarefa diz "esperando a capacidade do servidor voltar" ou "esperando o servidor ganhar uma CPU" | Retirada exclusiva (B2.2): a aperiódica que o servidor retirou da fila não está em nenhuma fila global. Sem a linha, ela sumia do painel e a janela mostrava CPU livre com aperiódica pronta, sem explicar por quê |
| D70 | Esporádica que viola o intervalo mínimo (B1.3, revisão) | **Substitui o "erro" da D31.** A violação vira **aviso** com a linha, os dois instantes, a distância e o mínimo; a esporádica fica carregada, mas **fora da simulação** (`ignored`, com o motivo), e as demais tarefas seguem. Na Tela 4 (`AddTask`), a tarefa que ficaria ignorada não é criada, com o motivo | A3.3.7: nenhum arquivo no formato pode falhar ao carregar, e um erro numa tarefa derrubava o arquivo inteiro. Ignorar com aviso é o mesmo tratamento da lista vazia (D31) e da tarefa recusada pelo B3 (D49). Na criação manual não faz sentido criar uma tarefa que nunca executa |
| D71 | Ícone de sorteio só com empate real (A4.3, revisão) | `TieBreakDraw` só é registrado quando o grupo de empate tem **mais de uma** tarefa | O servidor sozinho no grupo passava pelo ramo do sorteio e ganhava o ícone de dado sem ter havido sorteio (achado pelo simulador independente) |
| D72 | Seta de chegada dos servidores (RG3, revisão) | PS/DS: `Arrival` em cada ativação, com a nota "ativação do servidor: repõe a capacidade". SS: `Arrival` **só no ingresso** ("ingresso do Sporadic Server"); a capacidade dele volta pela reposição, que tem ícone próprio (D65). Altera a D46 | No SS a ativação periódica não repõe nada: a seta a cada período sugeria uma reposição que não existe |
| D73 | Id livre (A3.3.2, R18) | O id aceita qualquer caractere, menos `;` (separa os campos) e quebra de linha; espaços nas pontas saem, como em todo campo. A unicidade sem diferenciar caixa compara também letras latinas com acento (`idKey` no `Parser.cpp`: Latin-1 e Latin Extended-A, então "ação" = "AÇÃO"). Na interface, todo id que entra em texto rich text é escapado (`toHtmlEscaped`: painel de estado, detalhe da tarefa) e o `QMessageBox` usa texto puro | O professor disse que o id não precisa seguir um padrão (R18). Antes, "t@1" = "T@1", mas "ação" ≠ "AÇÃO" (o `toupper` só trata A–Z), e um id com `<` ou `&` saía errado no painel de estado. O reconhecimento de servidor (D37) **não muda**: `BS/PS/DS/SS` + número continua sendo a forma de indicar um servidor |

---

## 5. Modelo de dados (`Model.h`) — contrato

> Estas são as definições-alvo. Estruturas são **dados**; a lógica fica em funções. **Sem ponteiros entre structs.** Tudo copiável por valor.

```cpp
#pragma once
#include <cstdint>
#include <string>
#include <vector>

using Tick = long long;                       // relógio global, em ticks
constexpr int  MAX_CPUS = 64;                 // D12
constexpr int  PERIODIC_ACTIVATION_LIMIT = 10;// D6 / A4.4

enum class TaskState  { NotArrived, Ready, Running, Dormant, Suspended, Terminated };   // D1
enum class TaskKind   { Periodic, Aperiodic, Sporadic };  // B; servidor = Periodic + ServerType (Server saiu na revisão do B: não era usado)
enum class ServerType { None, BS, PS, DS, SS };                                         // B: previsto

// Uma ocorrência (job) de uma tarefa periódica. D5.
struct Job {
    Tick release = 0, absDeadline = 0;
    Tick duration = 0, remaining = 0;
    bool missed = false;                      // perda de prazo já registrada (D9)
};

// TCB: ÚNICA estrutura com tudo da tarefa (A1.3).
struct Task {
    // --- campos do arquivo ---
    std::string id;                           // única, sem diferenciar caixa (D4)
    std::string color = "FFFFFF";             // "F0E0D0" normalizado em maiúsculas (D17); o parser sempre define
    Tick arrival = 0, duration = 0, period = 0, deadline = 0;   // 'deadline' já com o padrão aplicado (D8)
    std::string rawEvents;                    // lista_eventos crua (D30); B: vetor de eventos
    TaskKind kind = TaskKind::Periodic;
    ServerType server = ServerType::None;
    bool ignored = false;                     // fora do escopo do A (D7)
    std::string ignoredReason;
    // --- estado dinâmico ---
    TaskState state = TaskState::NotArrived;
    int cpu = -1, lastCpu = -1;               // índices em SystemSnapshot::cpus; -1 = nenhuma
    std::vector<Job> jobs;                    // frente = ocorrência corrente (NÃO usar std::deque)
    Tick nextRelease = 0;                     // próxima ativação; inicia em 'arrival'
    int released = 0, completed = 0;          // limite = PERIODIC_ACTIVATION_LIMIT
    // --- estatísticas ---
    Tick runTicks = 0, waitTicks = 0, firstStart = -1, finishTime = -1;
    int preemptions = 0, migrations = 0, deadlineMisses = 0;
    // --- ganchos do B (já presentes, sem uso no A) ---
    int basePriority = 0, effPriority = 0;    // herança/teto de prioridade
    std::string blockReason;                  // causa da suspensão (mutex, E/S, manual)
    Tick serverBudget = 0;                    // orçamento de servidor
};

struct CPU {
    int id = 0;
    int taskIndex = -1;                       // índice em tasks; -1 = sem tarefa
    bool on = true;                           // false = desligada (A1.2). Inicia true para só marcar transições
    int quantumUsed = 0;                      // ticks consecutivos da tarefa atual (para algoritmos com quantum)
    Tick ticksBusy = 0, ticksOff = 0;         // exibidos ao usuário (A1.2)
};

// Eventos que o Gantt desenha no instante exato. Q5: Arrival = entrada na fila de prontos (a cada ativação);
// Termination = fim de UMA ocorrência.
enum class OccurrenceType {
    Arrival, Termination, TaskFinished /*10ª ocorrência*/, DeadlineMiss,
    Dispatch /*só log, sem ícone*/, Preemption, Migration, TieBreakDraw,
    CpuOn, CpuOff, ManualEdit
};
struct Occurrence {
    OccurrenceType type = OccurrenceType::Arrival;
    int taskIndex = -1;                       // -1 = nenhuma
    int cpuIndex = -1;                        // -1 = nenhuma
    std::string note;                         // texto para log/tooltip (ex.: "enfileirada", descrição da edição)
};

// Estado completo no instante 'tick', depois de processá-lo (D3). É a ÚNICA fonte para o Gantt e para o histórico.
struct SystemSnapshot {
    Tick tick = 0;
    std::string algorithm = "RM";             // maiúsculas
    int quantum = 2;
    uint64_t seed = 1;                        // D14: sorteio sem estado
    std::vector<Task> tasks;                  // índice estável: nunca remover (marcar Terminated)
    std::vector<CPU> cpus;                    // tamanho = nº de CPUs atual
    std::vector<int> readyQueue;              // índices Ready (não Running), por ordem de chegada à fila
    std::vector<Occurrence> occurrences;      // o que aconteceu NESTE instante
};

// Resultado da leitura do arquivo (A3.3.6). 'errors' não vazio => nada carregado.
struct Config {
    std::string algorithm = "RM";             // padrões (A3.2)
    int quantum = 2;
    int cpuCount = 1;
    uint64_t seed = 1;
    std::vector<Task> tasks;                  // campos do arquivo; estado dinâmico no padrão
};
struct ParseResult {
    Config config;
    std::vector<std::string> errors;          // ex.: "Linha 4, campo 'cor': 'GG0000' não é hexadecimal (esperado RRGGBB)"
    std::vector<std::string> warnings;        // ex.: "Linha 6: tarefa 'A3' é aperiódica; ignorada no Projeto A"
    bool ok() const { return errors.empty(); }
};

// Edição manual (A1.5.2, A3.1, A3.4). Ver §9.
enum class EditKind { SetRemaining, Suspend, Resume, ForceFinish, Remove, ActivateNow,
                      SetArrival, SetDuration, SetPeriod, SetDeadline, SetColor,
                      SetAlgorithm, SetCpuCount, SetQuantum, SetSeed, AddTask };
struct Edit { EditKind kind = EditKind::SetRemaining; int taskIndex = -1; long long value = 0; std::string text; Task newTask; };
struct EditResult { bool ok = false; std::string message; };   // message explica a recusa (A3.4)
```

Funções-ajuda livres (inline em `Model.h` ou `Simulator.h`): `const Job* currentJob(const Task&)`, `bool isCandidate(const Task&)` (`Ready` ou `Running`, não `ignored`), `bool naturalIdLess(const std::string&, const std::string&)`.

---

## 6. Semântica da simulação (contrato do motor)

**Linha do tempo.** `history[0]` é o instante 0 já processado. Cada passo gera `history[k+1]` a partir de `history[k]`:

```cpp
SystemSnapshot makeNext(const SystemSnapshot& prev) {
    SystemSnapshot s = prev;  s.occurrences.clear();
    runOneTick(s);            // consome 1 tick: Running.remaining--, runTicks++, waitTicks++ (Ready),
                              //    CPU.ticksBusy/ticksOff, quantumUsed
    s.tick = prev.tick + 1;
    beginInstant(s);          // finishActivations -> releaseActivations -> checkDeadlines
    scheduleAndDispatch(s);   // escalonador (PriorityGroups) -> chooseTasks -> dispatch
    return s;
}
// instante 0: initState(config) = baseState(config) + beginInstant + scheduleAndDispatch.
// A edição manual (D28) é aplicada entre beginInstant e scheduleAndDispatch.
```
Nomes no código (`Simulator.cpp`): `runOneTick` (passo de execução), `finishActivations` (1), `releaseActivations` (2), `checkDeadlines` (3), `chooseTasks` (4, sorteio), `dispatch` (5 e 6); `beginInstant` encadeia 1–3 e `scheduleAndDispatch` encadeia 4–6.

**Ordem fixa dentro de um instante** (responde Q-A10):

1. **Conclusões.** Para cada tarefa com `jobs.front().remaining == 0`: ocorrência `Termination` (x = tick); remove o job; `completed++`; libera a CPU (`cpu.taskIndex=-1`, `task.cpu=-1`; `lastCpu` permanece). Se ainda há job pendente → `Ready`; senão, se `released == LIMIT` → `Terminated` + ocorrência `TaskFinished`; senão `Dormant`. Registrar `finishTime`.
2. **Ativações.** Para cada tarefa não `ignored` com `nextRelease == tick` e `released < LIMIT`: criar `Job{release=tick, absDeadline=tick+deadline, duration, remaining=duration}`, `released++`, `nextRelease += period`, ocorrência `Arrival` (nota "enfileirada" se já havia job). Estado: `NotArrived`/`Dormant` ⇒ `Ready`; `Ready`/`Running` ⇒ continua (backlog); `Suspended` ⇒ continua `Suspended`.
3. **Perdas de prazo.** Para cada job com `absDeadline <= tick` (numa execução normal é sempre `==`; o `<=` cobre um prazo reduzido por edição), `remaining > 0` e `!missed`: `missed=true`, `deadlineMisses++`, ocorrência `DeadlineMiss`.
4. **Escalonamento.** O escalonador do `snapshot.algorithm` devolve os `PriorityGroups` dos candidatos (`isCandidate`); `chooseTasks` pega grupo a grupo até preencher `M = cpus.size()` CPUs e só sorteia quando um grupo empatado não cabe nas CPUs que sobram (§7). Se `candidatos ≤ M`, todos executam e não há sorteio.
5. **Despacho** (`chosen` em ordem de escolha):
   a. `Running` fora de `chosen` ⇒ `Ready`, libera CPU, `preemptions++`, `Preemption`.
   b. `chosen` já `Running` ⇒ permanece (mesma CPU).
   c. `chosen` não `Running` ⇒ CPU livre, em **duas passadas**: primeiro as que podem voltar à `lastCpu` (se livre); depois as demais, na CPU livre de menor índice (assim uma tarefa sem afinidade não ocupa a CPU de outra e força uma migração); `state=Running`; `Dispatch`; se `lastCpu != -1 && lastCpu != cpu` ⇒ `Migration`, `migrations++`; `firstStart` se `-1`; `quantumUsed=0`; se a decisão teve `tieDraw` ⇒ `TieBreakDraw`.
   d. CPU sem tarefa ⇒ `on=false` (e `CpuOff` se estava ligada); CPU com tarefa e `on==false` ⇒ `on=true` + `CpuOn`.
6. `readyQueue` = tarefas `Ready` ordenadas por `(jobs.front().release, índice)`.

**Fim.** `finished(s)` ⇔ toda tarefa não `ignored` está `Terminated`. A última coluna desenhável é `tick-1`; o instante final só carrega ocorrências (ex.: o último `Termination`).

**Leitura do Gantt.** Coluna `k` ← `history[k]`: estado de cada tarefa e CPU em `[k,k+1)`; `occurrences` de `history[k]` são desenhadas em `x=k`.

**Utilização (informativa; prepara B3).** Painel com `U = Σ duracao/periodo` das tarefas simuladas; limite de Liu-Layland `n(2^(1/n) − 1)` para RM em 1 CPU; `U ≤ 1` para EDF em 1 CPU; para M CPUs `U ≤ M` como condição **necessária**. Só informa; no A não recusa tarefas.

---

## 7. Escalonadores e registro (A4.2)

**Política × mecanismo** (modelo do Arthur, adotado): o escalonador (**política**) só diz a **ordem de prioridade**; não altera o estado, não conhece CPUs, não sorteia. O `Simulator` (**mecanismo**) escolhe quem executa, faz o sorteio, despacha e cuida das filas. Assim um algoritmo novo não toca no motor (A4.2).

```cpp
// Índices de tasks agrupados por prioridade, do grupo mais prioritário ao menos.
// Tarefas do mesmo grupo continuam empatadas depois dos critérios (1)–(4) do A4.3.
using PriorityGroups = std::vector<std::vector<int>>;
using SchedulerFn    = PriorityGroups (*)(const SystemSnapshot&);
using KeyFn          = Tick (*)(const Task&);  // menor = mais prioritário

PriorityGroups scheduleRM (const SystemSnapshot&);
PriorityGroups scheduleEDF(const SystemSnapshot&);
void        registerScheduler(const std::string& name, SchedulerFn fn);  // chave em MAIÚSCULAS
SchedulerFn findScheduler(const std::string& name);                     // sem diferenciar caixa; nullptr se não existe
std::vector<std::string> schedulerNames();                              // alimenta o parser e a GUI
uint64_t    tieHash(uint64_t seed, Tick now, int taskIndex);            // splitmix64 (D14)
```

- **RM:** chave = `period`. **EDF:** chave = `jobs.front().absDeadline`.
- `compareTasks(a, b, key)` devolve -1/0/1: chave → (1) estava `Running` → (2) menor prazo **absoluto** da ocorrência corrente (Q11) → (3) menor `arrival` → (4) menor `duration`. `orderAndGroup` ordena os candidatos com `std::stable_sort` e junta em grupos os que dão 0. **O sorteio nunca fica no comparador** (comparador aleatório = comportamento indefinido no `sort`).
- `chooseTasks` (no `Simulator`): percorre os grupos; um grupo que cabe inteiro nas CPUs livres entra todo (sem sorteio); o primeiro que não cabe é ordenado por `tieHash` e só os `slotsLeft` primeiros entram, marcados com `tieDraw` (ícone de sorteio, A4.3). Isso cobre o atalho "candidatos ≤ M ⇒ todos executam".
- O registro é um mapa estático local criado na primeira chamada já com RM e EDF (sem problema de ordem de inicialização estática). `registerScheduler` permite incluir algoritmos sem editar `Scheduler.cpp`.
- **Extensibilidade provada por teste:** `tests.cpp` registra um escalonador FIFO e roda uma simulação sem tocar no motor. (Opcional, só no fim: carregar `SchedulerFn` de uma DLL com `QLibrary`.)
- Adicionar um algoritmo = escrever 1 função-chave + 1 linha no registro (ou 1 chamada a `registerScheduler`).

---

## 8. Parser (A3.3.x)

`parser::parseConfig(const std::string& text)` e `parser::serializeConfig(const Config&)` (ida e volta), no `namespace parser`. Limites próprios do parser em `Parser.h`: `MAX_QUANTUM` (10⁶) e `MAX_FIELD_VALUE` (10⁹).

**Pré-processamento:** converter UTF-16 (BOM `FF FE`/`FE FF`) e texto que não é UTF-8 válido (lido como ANSI/Windows-1252) para UTF-8, com aviso; remover BOM UTF-8; normalizar CRLF/CR → LF; separar linhas **guardando o número original**; descartar linhas vazias ou só com espaços; 1ª linha útil = sistema; demais = tarefas. Em cada linha: dividir por `;`, preservando campos vazios; remover `;` final; `trim` em cada campo; comparar textos sem diferenciar caixa.

**Linha do sistema:** `algoritmo;quantum;qtde_cpus`. Campos ausentes ⇒ padrão (aviso informativo). Algoritmo desconhecido ⇒ **erro** listando `schedulerNames()`. `quantum` inteiro em `0..10⁶` (D13). `qtde_cpus` em `1..MAX_CPUS`.

**Linha de tarefa:** `id;cor;ingresso;duracao;periodo;prazo;lista_eventos` — `lista_eventos` = tudo depois do 6º `;` (D30). Obrigatórios: `id`, `ingresso`, `duracao`, `periodo`. Opcionais: `cor` (vazia ⇒ paleta automática: 12 cores fixas bem distintas e, depois, uma sequência que percorre as 2²⁴ cores sem repetir; nunca escolhe cor quase preta, quase branca ou já usada), `prazo` (vazio/0 ⇒ `periodo`), `lista_eventos`.

**Erros fatais** (mensagem: linha, campo, valor, motivo, o que seria válido): menos de 2 linhas úteis; algoritmo desconhecido; `quantum`/`qtde_cpus` inválidos; `id` vazio ou duplicado (sem caixa); `cor` fora de `RRGGBB`; `ingresso < 0`; `duracao ≤ 0`; `periodo` não inteiro ou fora de `-10⁹..10⁹` (**no B, `periodo < 0` é esporádica**; no A era erro, Q10); esporádica com instante inválido ou que viola o intervalo mínimo (D31); `prazo < 0`; número não inteiro ou > 10⁹; campos obrigatórios ausentes. Arquivo só com tarefas aperiódicas **carrega com aviso** (revisto na Fase 7: o arquivo obedece ao formato, A3.3.7, e o A4.4 manda ignorar e informar); a simulação termina no instante 0.

**Avisos (Etapa B1):** esporádica sem instantes (ignorada), instantes ordenados, prazo padrão da esporádica, servidor reconhecido (política só no B2), aperiódicas "concorrem direto" (sem servidor) ou "esperam na fila de aperiódicas" (com servidor) (D31–D37). **Avisos do A:** tarefa aperiódica ignorada (D7, só no A); cor repetida ou preta (a tarefa recebe outra cor, D17); `prazo > periodo`; `duracao > periodo`; `lista_eventos` não vazia (guardada); campos opcionais ausentes (padrão aplicado). IDs com prefixo de servidor **não** geram aviso nem tratamento especial no A (Q12).

**Tabela de mensagens** (ideia do Arthur, mantida): cada mensagem tem um código (`MsgCode`) ligado à severidade (erro/aviso) e a um modelo de texto com `{}` (`MESSAGES`); `addMessage` monta o texto. Assim a severidade de cada caso fica num único lugar, fácil de mudar se o professor responder diferente. Todos os campos de uma linha são validados, para o usuário ver **todos** os erros de uma vez.

Inteiros aceitam sinal `+` (`+5`). **Robustez:** nunca lançar exceção para o chamador (`parseConfig` protege a leitura com `try/catch` e converte uma falha interna no erro `InternalError`); arquivo vazio, binário, linha gigante e 100 000 tarefas devem retornar resultado sensato. Todo arquivo que obedeça ao formato **deve** carregar (A3.3.7).

---

## 9. Histórico, navegação e edição (A1.5.x, A3.1, A3.4)

```cpp
class Simulator {
public:
    Simulator();                                    // history com 1 snapshot vazio (o registro de escalonadores é automático, §7)
    bool load(const Config&);                       // zera e gera history[0]
    void reset();
    bool stepForward();                             // cursor++ se já existe; senão calcula; false se terminou
    bool stepBack();                                // cursor-- (O(1)); false no instante 0
    RunSummary jumpTo(Tick tick, std::size_t maxBytes = DEFAULT_MAX_HISTORY_BYTES); // mensagem vazia = chegou
    RunSummary runToEnd(Tick maxTicks = NO_TICK_LIMIT,
                        std::size_t maxBytes = DEFAULT_MAX_HISTORY_BYTES);   // A1.5.3; para por limite, com mensagem
    // RunSummary { bool finished; Tick ticks; std::string message; }. Sem limite de instantes (A2.4);
    // DEFAULT_MAX_HISTORY_BYTES = 1 GiB no núcleo; a interface passa a metade da memória livre.
    EditResult applyEdit(const Edit&);              // valida; se ok, trunca o futuro e recalcula (D15, D28)
    bool isFinished() const;                        // finished(current())
    const SystemSnapshot& current() const;          // history[cursor]
    const std::vector<SystemSnapshot>& history() const;
    size_t cursor() const;
private:
    std::vector<SystemSnapshot> history_;  size_t cursor_;
    Config config_;                         // base para editar o instante 0 (não existe history[-1])
    std::vector<std::vector<Edit>> edits_;  // edits_[k] = edições feitas no instante k, em ordem
};
// Regra da edição como função livre (D21): EditResult applyEditTo(SystemSnapshot&, const Edit&)
```

- O relógio exibido é sempre `current().tick` (retroceder/avançar altera o relógio global — A1.5.2).
- **Memória:** ~10 tarefas × 1 000 ticks ≈ poucos MB; 100 × 10 000 pode passar de 200 MB. `runToEnd`, `jumpTo` e o "avançar" estimam o uso (`estimateSnapshotBytes` × nº de snapshots) e param com mensagem clara antes de passar do teto. **Não há limite de instantes** (A2.4; o antigo `DEFAULT_MAX_TICKS = 2 000 000` saiu na Fase 7). O teto de memória é a metade da memória física livre (`MainWindow::historyMemoryBudget`; 1 GiB no núcleo e nos testes): o A1.5.2 exige o histórico inteiro em memória, então a única restrição real é a memória da máquina, e parar antes evita que o programa feche por falta dela. Com 16 GB e 100 tarefas, isso dá centenas de milhares de instantes. Otimização não feita: snapshots-chave a cada 64 ticks + re-simulação.
- **Mecânica da edição em `k`:** `s = history[k-1]` → `runOneTick` → `beginInstant` → **reaplicar `edits_[k]`** (edições já feitas neste instante, senão a 2ª apagaria a 1ª) → **validar e aplicar a nova** (registra `ManualEdit`) → `releaseActivations` + `checkDeadlines` de novo (a edição pode trazer uma ativação ou um prazo para agora; os dois são idempotentes) → `scheduleAndDispatch` → `history.resize(k)`; `push(s)`; `edits_[k] += edit`. Para `k == 0`: partir de `baseState(config_)`. A validação ocorre numa cópia; se recusada, **nada muda** (`history`, `cursor`, `edits_`) e `EditResult.message` explica o motivo. Toda edição de tarefa exige índice válido e tarefa simulada (aperiódica ignorada é recusada).

| Edição | Regra de validação (mensagem de recusa explica o motivo) |
|---|---|
| `SetRemaining` | `1 ≤ valor ≤ duration` da ocorrência corrente; exige job pendente. Para concluir, usar `ForceFinish` |
| `Suspend` | Só `Ready`, `Running` ou `Dormant`. `NotArrived`/`Terminated`: recusa. Libera CPU; `blockReason="manual"` |
| `Resume` | Só `Suspended`; volta a `Ready` (tem job) ou `Dormant` |
| `ForceFinish` / `Remove` | Qualquer estado não terminal; libera a CPU, descarta ocorrências pendentes, vira `Terminated` (índices nunca são removidos). `ForceFinish` registra `TaskFinished` (nota "término forçado"); `Remove` só a `ManualEdit`. `Terminated` não volta (recusa) |
| `ActivateNow` | Só `Dormant` e `released < 10`; cria job em `tick` (`Arrival` com nota "ativação manual") e o período passa a contar daqui (`nextRelease = tick + period`) |
| `SetArrival` | Só `NotArrived`; novo valor ≥ `tick` (se = `tick`, a tarefa é ativada neste instante) |
| `SetDuration`/`SetPeriod`/`SetDeadline` | Inteiros em `1..10⁹`; valem para ocorrências futuras (a corrente mantém a duração). Período: próxima ativação = última + novo período (nunca no passado). Prazo: o prazo absoluto das ocorrências pendentes ainda sem perda é recalculado; se cair no passado, a perda é registrada na hora |
| `SetColor` | Mesmas regras do parser (`#` tolerado). **Recusa** se repetida, quase preta ou quase branca (no arquivo é aviso + troca automática; numa edição o usuário escolhe outra): A2.1 |
| `SetAlgorithm` | Qualquer do registro; vale a partir do instante atual |
| `SetCpuCount` | `1..MAX_CPUS`; ao reduzir, quem estava nas CPUs removidas volta a `Ready` com `Preemption` (nota "CPU removida"); CPU nova começa desligada com `ticksOff = tick` (invariante 7) |
| `SetQuantum`/`SetSeed` | Quantum em `0..10⁶` (D13); semente ≥ 0 |
| `AddTask` | Validada pelo **próprio parser** (arquivo montado com as tarefas atuais + a nova): ID único sem caixa, números, cor (automática se vazia), prazo padrão; `arrival ≥ tick`; entra no fim de `tasks` |
| Estado `Running`/`Ready` direto | **Sempre recusado**: "o estado Executando é decidido pelo escalonador; suspenda a tarefa ou altere parâmetros" |

Estado `Running` na GUI aparece como somente leitura; os botões oferecidos são Suspender, Retomar, Forçar término, Ativar agora, Editar parâmetros.

---

## 10. Visualização (A2.x, RG3)

**Convenções da seção 6.4 do livro do Maziero** (A2.5; figuras 6.1–6.10 conferidas, capturas em `docs/ref/`, fora do Git): eixo Y com seta para cima e um rótulo por tarefa (t1 colado no eixo X); eixo X com seta para a direita, rótulo "t" e um número por instante; linhas verticais pontilhadas cinza a cada instante; cada tarefa é uma barra contínua com contorno preto, **cor sólida = executando**, **branco = pronta**, nada fora do sistema; trechos consecutivos no mesmo estado formam um único retângulo. O livro não tem ícones: os do enunciado (A2.2, RG3) são desenhados por cima desse estilo. O que o enunciado já fixa:

**Layout.** Eixo X = tempo (rótulo a cada tick; a cada *n* ∈ {1, 2, 5, 10, 20, 50…} quando o zoom é pequeno). **Painel superior: uma linha por tarefa**, ID decrescente para cima (**menor ID colado no eixo X**, ordem natural), com amostra de cor + ID. **Painel inferior: uma linha por CPU** (CPU1 no topo), mesma escala, mostrando a tarefa que ocupou a CPU e os períodos desligados. Tarefas `ignored` não têm linha (aparecem cinzas na tabela). Legenda sempre visível (inclusive nas imagens). Título com algoritmo, nº de CPUs, semente e tick final.

**Células (tarefa × tick):** `Running` = sólido na cor + texto `CPUk` (cor do texto por luminância); `Ready` = retângulo branco com contorno; `Suspended` = preto pontilhado; `Dormant`/`NotArrived`/`Terminated` = nada. CPU desligada = hachura cinza diagonal. Pontos e hachura são desenhados um a um (e não por padrão de pincel), para sair igual no PNG e no SVG.

**Projeto B (B4, D59–D64).** O estilo de cada célula vem de `ganttCellOf` (`Model.h`, D63). Tabela completa:

| Estado da tarefa (`GanttCell`) | Desenho | Origem |
|---|---|---|
| periódica `Running` (`Running`) | cor sólida, contorno fino preto, `CPUk` | A2.1, D2 |
| servidor `Running` (`ServerRunning`) | branco com hachura "\" na cor do servidor, contorno preto, sem `CPUk` | B4, D59 |
| aperiódica/esporádica `Running` (`AperiodicRunning`) | cor sólida, borda grossa tracejada preta e branca, `CPUk` | B4, D60 |
| `Ready`, qualquer tipo (`Ready`) | retângulo branco com contorno | A2.1, D61 |
| `Suspended`, qualquer tipo (`Suspended`) | preto pontilhado | A2.1, D61 |
| `NotArrived`/`Dormant`/`Terminated` (`None`) | nada | D2 |
| CPU desligada (painel de CPUs) | hachura "/" cinza fina | A1.2, D11 |
| CPU com aperiódica (painel de CPUs) | estilo da aperiódica + "A1 (SS01)" se couber | RG3, D62 |

**Ícones** (formas desenhadas com `QPainterPath`, sem fontes/emoji) — cada tipo distinto, todos na legenda:

| `OccurrenceType` | Ícone | Posição |
|---|---|---|
| `Arrival` | seta ↑ verde | `x=k`, linha da tarefa (a **cada ativação**, Q5) |
| `Termination` | seta ↓ azul | `x=k`, linha da tarefa (**cada ocorrência** concluída, Q5) |
| `TaskFinished` | seta ↓ azul com barra | idem (última ocorrência: 10ª da periódica, a única da aperiódica, a do último instante da esporádica) |
| `DeadlineMiss` | X vermelho + linha tracejada | `x=k` (prazo absoluto) |
| `Preemption` | triângulo laranja | `x=k`, onde a tarefa saiu da CPU |
| `Migration` | seta dupla roxa | `x=k` |
| `TieBreakDraw` | dado (quadrado com pontos) | `x=k`, tarefa sorteada que (re)começa (A4.3) |
| `CpuOff` / `CpuOn` | símbolo liga/desliga cinza cortado / verde | painel de CPUs |
| `ManualEdit` | losango magenta | `x=k`, na linha da tarefa; edição do sistema (algoritmo, CPUs…) sobre o eixo X |
| `BudgetExhausted` | círculo vazado verde-azulado cortado | `x=k`, linha do servidor PS/DS/SS, quando a capacidade chega a 0 executando aperiódicas (D65) |
| `BudgetReplenished` | círculo cheio verde-azulado com "+" | `x=k`, linha do SS, na reposição (início do intervalo ativo + T_s, D66) (D65) |
| `Dispatch` | (sem ícone; só log) | — |

Para ícones do mesmo instante não se cobrirem, cada tipo ocupa uma parte da faixa da linha: chegada na metade de cima, término na de baixo, X da perda de prazo e dado do sorteio nos cantos de cima, preempção/migração/edição embaixo.

**Interação.** Zoom 4–64 px/tick (Ctrl + roda do mouse); rolagem H/V; legenda fixa embaixo, fora da rolagem; destaque amarelo do instante atual; tooltip (tarefa, CPU, tick, estado, ocorrência corrente com restante e prazo, ocorrências do instante); no passo a passo, redesenha a cada passo e rola até o tick atual; no modo completo mostra só o resultado final (A1.5.3). Painel textual com intervalos desligados por CPU e totais (ticks e %) (A1.2).

**Renderizador único:**

```cpp
struct GanttOptions { int tickWidth = 24, rowHeight = 28; bool showCpuPanel = true, showLegend = true;
                      Tick fromTick = 0, toTick = -1; QString title; };
class GanttRenderer {
public:
    static QSize contentSize(const std::vector<SystemSnapshot>&, size_t upto, const GanttOptions&);
    static void  paint(QPainter&, const QRectF& target, const std::vector<SystemSnapshot>&, size_t upto, const GanttOptions&);
    static bool  exportPng(const QString& path, const std::vector<SystemSnapshot>&, const GanttOptions&, QString* err);
    static bool  exportSvg(const QString& path, const std::vector<SystemSnapshot>&, const GanttOptions&, QString* err);
};
```

`paint` desenha só a faixa visível (rápido com 100 000 ticks). **Exportação (A2.4):** gera automaticamente **PNG + SVG da simulação inteira** (tarefas + CPUs + legenda + título) ao fim da simulação, nos dois modos; também há "Exportar imagem" no menu a qualquer momento. Nos dois formatos o `tickWidth` parte de 24 e diminui até 4 para caber em ~30 000 px de largura. SVG: sempre um arquivo só, completo (sem teto; ~10 MB para 93 000 instantes). PNG: se ainda não couber (ou passar de ~100 milhões de pixels), divide em `<nome>_parte_N.png`, cada parte com título, eixos e legenda. O `GanttWidget` reduz o zoom se a largura passar do limite de um QWidget (16 777 215 px); a exportação não tem esse limite. Nome: `gantt_<config>_<aaaammdd-hhmmss>.png/.svg`, na pasta escolhida (padrão: a do arquivo de configuração; se sem permissão, `Documentos`). **Nunca** capturar a janela.

---

## 11. Interface (telas) e PDF de entrega

Numerar cada elemento nos comentários: `// [TELA 1 / E1.3] origem: history[cursor].tick`. Manter uma tabela viva Tela → Elemento → Origem da informação; ela vira o `telas_projeto_a.pdf` (regra de entrega).

| Tela | Conteúdo |
|---|---|
| **1. Principal** | Menu (Arquivo: abrir, salvar configuração, exportar imagem, sair; Simulação; Ajuda). Barra: abrir, reiniciar, retroceder, avançar, play/pausa, executar até o fim, ir para tick N, velocidade, modo (passo a passo / completo). Centro: Gantt de tarefas + CPUs + legenda. Dock direito: estado do sistema (relógio, algoritmo, quantum, semente, CPUs ligadas/desligadas e o que cada uma executa, filas Prontos/Dormentes/Suspensos/Novos/Terminados, utilização), **tabela de TCBs** (todas as colunas), detalhe da tarefa selecionada com botões de edição. Dock inferior: log de ocorrências, avisos e erros |
| **2. Resultado do carregamento** | Erros fatais ou avisos (linha, campo, motivo), tarefas carregadas e ignoradas |
| **3. Editar tarefa** | Campos da tabela do §9, ações (suspender, retomar, forçar término, ativar agora); recusa mostra o motivo |
| **4. Nova tarefa** | Mesmos campos, com padrões |
| **5. Configurações do sistema** | Algoritmo, quantum, CPUs, semente, zoom, pasta de exportação |
| **6. Fim da simulação** | Resumo (ticks, perdas de prazo, tempo desligado por CPU) e caminhos das imagens geradas |

Requisitos de usabilidade (A5): botões habilitados só quando fazem sentido; toda recusa e todo erro em português claro com o motivo; nunca travar a janela (limite em `runToEnd`).

**Como ficou (Fase 6):**
- **Tela 1:** barra em duas linhas (controle: abrir, reiniciar, retroceder, avançar, play/pausa, executar até o fim; ajustes: ir para o instante N, velocidade em ms/passo, modo, zoom, exportar). Botões só com texto (símbolos dependem da fonte). Atalhos: Ctrl+O, Ctrl+S, Ctrl+E, Ctrl+R, Ctrl+←/→, F5 (até o fim), F6 (play), Ctrl+N (nova tarefa), Ctrl +/- (zoom). Docks: estado do sistema (inclui os intervalos em que cada CPU ficou desligada, A1.2), tabela de TCBs com todas as colunas (aperiódica aparece cinza, como "Ignorada"), detalhe da tarefa + botões de estado, registro (até 5 000 linhas). Mensagens não bloqueiam a janela.
- **Tela 2** aparece só se houver erros ou avisos (sem nada a relatar, o carregamento vai só para o registro).
- **Modo completo:** ao escolher (ou ao abrir um arquivo nesse modo) executa até o fim e mostra o resultado final; a navegação continua disponível.
- **Fim da simulação:** ao chegar ao último instante (por qualquer caminho) exporta PNG + SVG uma vez por linha do tempo (de novo só depois de uma edição), com cursor de espera, e abre a Tela 6. Pasta: a escolhida na Tela 5 → a do arquivo de configuração → Documentos.
- **Parada sem fim:** se só restam tarefas suspensas que não mudam mais (`stalled`), "executar até o fim" para com mensagem pedindo para retomá-las ou forçar o término.
- **`main.cpp`:** `sim_gui <arquivo>` abre já carregado; `sim_gui --exportar <arquivo> <pasta>` gera as imagens sem janela (plano B da defesa e teste do `dist/`).
- Classes da interface sem `Q_OBJECT` (conexões por lambda): não precisam de `moc` próprio.

---

## 12. Convenções de código

- Cabeçalho de **cada arquivo**: propósito, requisitos atendidos (`A1.2`, `RG6`…), decisões usadas (`D10`…).
- Cada função/struct: **o quê e o porquê** (RG6). Comentar decisões não óbvias com a justificativa técnica.
- `-Wall -Wextra -Wpedantic` sem warnings; sem `new/delete` crus; sem globais mutáveis; sem Qt em `Model/Parser/Scheduler/Simulator`; só STL.
- Perguntas abertas: `// PERGUNTA EM ABERTO Q-xx: <padrão adotado e onde trocar>`.
- Nomes: tipos `PascalCase`; funções e variáveis `camelCase`; constantes `UPPER_SNAKE`.
- Um commit por passo lógico, mensagem no imperativo, ex.: `Parser: valida cor RRGGBB com mensagem por linha`.

---

## 13. Estratégia de testes

Resumo; o detalhe (cenários, entradas e saídas esperadas) está em `testes.md`: cenários dourados **G1–G6** calculados à mão, casos do parser **P1–P14**, invariantes verificadas a cada tick em fuzz (conservação de trabalho: nunca há tarefa `Ready` com CPU desligada), determinismo, ida e volta do histórico, teste de extensibilidade (escalonador FIFO) e checklist manual da GUI.

---

## 14. Ganchos já previstos para o Projeto B

- `TaskKind`/`ServerType` já existem no modelo; no A o prefixo `BS/PS/DS/SS` não é interpretado (Q12) e `ignored` (aperiódicas) é só uma flag. No B: reconhecer o prefixo no parser e `periodo < 0` como esporádica.
- `Task.rawEvents` guarda `lista_eventos`; o B acrescenta `std::vector<TaskEvent>` sem limite de tamanho.
- `Suspended` com `blockReason` e `effPriority` separada de `basePriority` ⇒ mutex, herança/teto de prioridade, inversão de prioridades, E/S, troca de dados.
- Fila global de aperiódicas acessada pelos servidores; servidor = `Task` periódica com `serverBudget` (reposição no B). O escalonador recebe o `SystemSnapshot` inteiro, então campos novos não quebram RM/EDF. **Etapa B1 (feito):** `SystemSnapshot.aperiodicQueue`, `Task.sporadicOffsets`, `Task.server` lido do id e a regra "sem servidor concorre direto" (D31–D38). **Etapa B2 (feito):** retirada exclusiva no despacho (`Task.servedBy`), capacidade global consumida por CPU (`serverBudget`), reposição de PS/DS/SS, BS nas CPUs que sobram, fim do servidor (Q-B9) e `stalled` revisto (D39–D48). **Etapa B3 (feito):** teste de escalonabilidade em `Scheduler` (`Utilization`, `utilizationCeiling`, `admit`), aplicado na carga tarefa a tarefa e no `AddTask` (D49–D58). **Gancho do B4:** por CPU e por tick, `cpus[c].taskIndex` é a aperiódica e `tasks[...].servedBy` o servidor; o servidor `Running` tem `cpu = -1`.
- Renderizador com mapa **estado → estilo** (pen/brush/padrão) para os preenchimentos de servidor e aperiódica (B4). Tipo de ocorrência desconhecido ⇒ ícone genérico + entrada na legenda.
- Teste de escalonabilidade (B3): função pura `admit(algoritmo, m, utilização aceita, tarefa)` que aceita ou recusa com motivo (feito, D49–D58); o painel de utilização do A passou a usá-la.
- A API de edição (`AddTask`) já serve para criar aperiódicas/esporádicas durante a execução.
- Orçamento de arquivos: o A usa 18 de 20; planejar fusões no B (Q-A1).

---

## 15. Defesa: perguntas prováveis (todos devem saber responder)

1. **Por que fila única global?** A1.2 exige; evita ociosidade; custo: migração entre CPUs, mitigado por afinidade (D10).
2. **Por que `Dormant` separada de `Suspended`?** Semântica distinta (espera de período × impedimento); Q3; D1.
3. **E se o período chega antes de a ocorrência terminar?** Enfileira (backlog); a tarefa continua e a perda de prazo é marcada (D5, D9).
4. **Como o sorteio fica reproduzível ao retroceder?** Hash sem estado de `(semente, tick, índice)` (D14).
5. **Como incluir um escalonador novo sem tocar no motor?** Função + registro (A4.2); mostrar o teste FIFO.
6. **Como funciona retroceder e qual o custo?** Snapshot por tick; retroceder é mover o cursor; memória estimada e limitada (D16).
7. **Por que `MAX_CPUS = 64`?** D12.
8. **Por que o escalonador roda a cada tick? Complexidade?** Preemptivo; O(M·n) por tick, irrelevante em simulação.
9. **Onde está o TCB e o que guarda?** `Task` em `Model.h` (A1.3).
10. **Como sabem que RM/EDF estão corretos?** Cenários G1/G2 calculados à mão + invariantes em fuzz.
11. **Como o quantum entraria num algoritmo por fatia de tempo?** `CPU.quantumUsed` + `SystemSnapshot.quantum`, lidos pela função do escalonador (D13).
12. **Por que Qt e como garantem o standalone?** D26 + resposta do professor; mostrar a pasta `dist/` rodando sem Qt instalado.
13. **Por que o Gantt exportado não é print?** O mesmo `GanttRenderer::paint` desenha em `QImage`/`QSvgGenerator`.
14. **O que acontece com arquivo inválido? E com arquivo válido incomum?** D18; testes P1–P14.

Roteiro dos 10 minutos: 0–2 compilar ao vivo (`cmake -S . -B build`, `cmake --build build`) e abrir; 2–3 carregar config de pasta qualquer + arquivo inválido; 3–5 passo a passo, retroceder, edição válida e edição recusada; 5–6 G2 (RM com perda de prazo × EDF sem perda); 6–7 multi-CPU, CPU desligada, sorteio; 7–8 modo completo + imagem exportada; 8–10 código e perguntas. Ter tudo pré-configurado; levar `dist/` pré-compilado como plano B.

---

## 16. Questões em aberto

Ver `enunciado.md` §5 (Q-A1 … Q-B3). Cada uma tem um **padrão adotado**; implementar o padrão em um único ponto de decisão e comentar `// PERGUNTA EM ABERTO Q-xx`.
