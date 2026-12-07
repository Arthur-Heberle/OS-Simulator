// =============================================================================
// Simulator.cpp — Motor da simulação (design.md §6) e classe Simulator.
// Contrato em Simulator.h. A política dos servidores da Etapa B2 (BS, PS, DS,
// SS) está na seção "Servidores" abaixo (D39–D47). Etapa B3: o AddTask passa
// pelo teste de escalonabilidade (admit, Scheduler.h) em applyEditTo (D54).
// Eventos de capacidade dos servidores no Gantt (esgotada, reposição do SS):
// runOneTick e updateServers (D65). Revisão final do B: intervalo ativo do SS
// pela regra do capítulo (updateSporadicIntervals, D66), sorteio só com
// empate de verdade (chooseTasks, D71) e o SS sem seta de chegada a cada
// período (releaseActivations, D72).
// =============================================================================
#include "Simulator.h"
#include "Parser.h"   // regras de validação do arquivo (AddTask, SetColor)
#include <algorithm>
#include <cctype>
#include <string>

// ---------------------------------------------------------------------------
// Linha do tempo (D3): o tick t é o intervalo [t, t+1). history[k] é o estado
// depois de processar o instante k: suas CPUs dizem quem executa em [k, k+1)
// e suas ocorrências aconteceram em x = k. O Gantt lê a coluna k direto de
// history[k].
// ---------------------------------------------------------------------------

// Um instante é processado em duas metades; a edição manual entra entre elas
// (D28), para o escalonador já ver o estado editado.

// 1ª metade: conclusões -> ativações -> servidores -> perdas de prazo. Os
// servidores vêm depois das ativações para enxergar as aperiódicas que chegam
// neste mesmo instante: no capítulo, a aperiódica que chega junto com a
// ativação do PS é atendida (Fig. 2.15, t = 5) (D43).
void beginInstant(SystemSnapshot& s) {
    finishActivations(s);
    releaseActivations(s);
    updateServers(s);
    checkDeadlines(s);
}

static void updateSporadicIntervals(SystemSnapshot& s, SchedulerFn scheduler);

// 2ª metade: escalonamento -> despacho (e fila de prontos) -> intervalo ativo
// do Sporadic Server, que depende de quem ficou com as CPUs (D66).
void scheduleAndDispatch(SystemSnapshot& s) {
    // O algoritmo vem do snapshot porque pode mudar durante a simulação [A3.1].
    SchedulerFn scheduler = findScheduler(s.algorithm);
    PriorityGroups groups = scheduler ? scheduler(s) : PriorityGroups{};

    // Escolhe quem executa e despacha. Sem servidor, as aperiódicas/
    // esporádicas já estão entre as candidatas do escalonador (D35); com
    // servidor, são os servidores escolhidos que as executam, retirando-as
    // da fila de aperiódicas [B2.2] (D40, D41).
    dispatch(s, chooseTasks(s, groups));
    updateSporadicIntervals(s, scheduler);
}

SystemSnapshot baseState(const Config& config) {
    SystemSnapshot s;
    s.tick = 0;
    s.algorithm = config.algorithm;
    s.quantum = config.quantum;
    s.seed = config.seed;
    s.tasks = config.tasks;
    for (Task& task : s.tasks) {
        // Primeira ativação: o ingresso; na esporádica, ingresso + 1º instante [B1.3].
        task.nextRelease = firstRelease(task);
        task.serverBudget = initialBudget(task);  // servidor começa com a capacidade cheia
    }
    s.cpus.resize(config.cpuCount);
    for (int i = 0; i < config.cpuCount; i++) {
        s.cpus[i].id = i;
    }
    return s;
}

SystemSnapshot initState(const Config& config) {
    SystemSnapshot s = baseState(config);
    beginInstant(s);
    scheduleAndDispatch(s);
    return s;
}

SystemSnapshot makeNext(const SystemSnapshot& prev) {
    SystemSnapshot next = prev;
    next.occurrences.clear();          // a cópia trouxe os eventos do instante anterior

    runOneTick(next);                  // consome [prev.tick, prev.tick + 1)
    next.tick = prev.tick + 1;
    beginInstant(next);
    scheduleAndDispatch(next);
    return next;
}

bool finished(const SystemSnapshot& s) {
    for (const Task& t : s.tasks) {
        if (!t.ignored && t.state != TaskState::Terminated) {
            return false;
        }
    }
    return true;
}

// Ainda falta registrar uma perda de prazo de alguma ocorrência pendente
// (sem prazo, NO_DEADLINE, nunca há)? Enquanto faltar, o tempo ainda muda algo.
static bool deadlineAhead(const Task& t, Tick now) {
    for (const Job& job : t.jobs) {
        if (!job.missed && job.absDeadline != NO_DEADLINE && job.absDeadline > now) return true;
    }
    return false;
}

// Aperiódica/esporádica que nunca mais executa sem o usuário agir (D38, D48):
// já liberou todas as ocorrências, não tem perda de prazo por registrar e
// está suspensa, ou pronta à espera de um servidor que não volta sozinho (o
// servidor que a prendeu está suspenso, ou, se livre, todo servidor vivo
// está suspenso). Sem servidor no sistema ela disputa a CPU (R1): não para.
static bool stuckAperiodic(const SystemSnapshot& s, const Task& t, bool serverPresent) {
    if (t.released < activationLimit(t) || deadlineAhead(t, s.tick)) return false;
    if (t.state == TaskState::Suspended) return true;
    if (t.state != TaskState::Ready || !usesAperiodicQueue(t, serverPresent)) return false;
    if (t.servedBy >= 0) return s.tasks[t.servedBy].state == TaskState::Suspended;
    for (const Task& other : s.tasks) {
        if (!other.ignored && isServer(other) && other.state != TaskState::Terminated &&
            other.state != TaskState::Suspended) {
            return false;
        }
    }
    return true;
}

bool stalled(const SystemSnapshot& s) {
    const bool serverPresent = hasServer(s.tasks);
    bool anyBlocked = false;
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        const Task& t = s.tasks[i];
        if (t.ignored || t.state == TaskState::Terminated) continue;
        if (isServer(t)) {
            // Servidor (D47): enquanto não fez as 10 ativações (o BS não tem
            // ativações) o tempo ainda muda algo. Depois, só fica vivo por
            // causa de aperiódicas que pode atender; se todas estão paradas
            // para sempre, ele também está.
            if (t.server != ServerType::BS && t.released < PERIODIC_ACTIVATION_LIMIT) return false;
            bool hasWork = false;
            for (const Task& a : s.tasks) {
                if (a.ignored || !isAperiodicKind(a) || a.state == TaskState::Terminated) continue;
                if (a.servedBy != -1 && a.servedBy != i) continue;
                if (!stuckAperiodic(s, a, serverPresent)) return false;
                hasWork = true;
            }
            if (!hasWork) return false;  // sem trabalho ele termina na próxima fronteira (D47)
            anyBlocked = true;
            continue;
        }
        if (isAperiodicKind(t)) {
            if (!stuckAperiodic(s, t, serverPresent)) return false;
        } else if (t.state != TaskState::Suspended || t.released < activationLimit(t) ||
                   deadlineAhead(t, s.tick)) {
            return false;  // periódica ativa, ou suspensa que ainda tem ativação ou prazo pela frente
        }
        anyBlocked = true;
    }
    return anyBlocked;
}

// Fecha o intervalo ativo aberto do Sporadic Server e agenda a reposição do
// que foi consumido nele, em início do intervalo + período (capítulo §2.8.1:
// "RTi ... adicionando o valor do período da servidora ao tempo de início do
// intervalo"; "a quantidade a ser preenchida é igual à capacidade consumida no
// intervalo ativo") (R9, D45, D66). Sem consumo, não há o que repor.
static void closeSsInterval(Task& t) {
    if (t.ssIntervalStart < 0) return;
    if (t.ssConsumed > 0) {
        t.ssReplenishments.push_back(Replenishment{t.ssIntervalStart + t.period, t.ssConsumed});
    }
    t.ssIntervalStart = -1;
    t.ssConsumed = 0;
}

// Consome o intervalo [tick, tick+1) (D3): cada CPU ocupada desconta 1 do
// tempo restante da ocorrência que executa, e as estatísticas de CPU e de
// tarefa (tempo executando, esperando, ocupada, desligada) avançam 1. Uma
// aperiódica atendida por servidor desconta também 1 da capacidade global
// dele (R7, R13). Os eventos gerados aqui (capacidade esgotada) ficam no
// instante seguinte, que é quando passam a valer.
void runOneTick(SystemSnapshot& s) {
    // Capacidade de cada tarefa antes do tick, para registrar abaixo o
    // servidor cuja capacidade acabou neste tick.
    std::vector<Tick> budgetBefore;
    for (const Task& task : s.tasks) budgetBefore.push_back(task.serverBudget);
    for (auto& cpu : s.cpus){
        if (cpu.taskIndex == -1){
            cpu.ticksOff++;
        }
        else{
            Task& task = s.tasks[cpu.taskIndex];
            task.jobs.front().remaining--;   // consome a ocorrência corrente (D5)
            task.runTicks++;
            cpu.ticksBusy++;
            cpu.quantumUsed++;
            // Aperiódica atendida por servidor: cada CPU gasta 1 de capacidade
            // por tick, da capacidade global do servidor (R7, D40). O BS não
            // tem capacidade (R3).
            if (task.servedBy >= 0) {
                Task& server = s.tasks[task.servedBy];
                if (usesBudget(server)) server.serverBudget--;
                if (server.server == ServerType::SS) {
                    // Consumo do intervalo ativo (D66). updateSporadicIntervals
                    // sempre o abre no despacho em que o SS passa a executar;
                    // a abertura aqui é só defensiva, para nenhum consumo
                    // ficar sem reposição.
                    if (server.ssIntervalStart < 0) server.ssIntervalStart = s.tick;
                    server.ssConsumed++;
                }
            }
        }
    }
    for (Task& task : s.tasks) {
        // Tempo de espera: tarefas prontas que não executaram neste tick.
        if (task.state == TaskState::Ready) task.waitTicks++;
        // Servidor não ocupa CPU (quem ocupa é a aperiódica, D39): conta os
        // ticks em que executou por meio de pelo menos uma aperiódica.
        if (isServer(task) && task.state == TaskState::Running) task.runTicks++;
    }
    // Capacidade esgotada [RG3] (D65): o PS/DS/SS gastou a última unidade
    // executando aperiódicas. O evento fica no instante seguinte (quem chama
    // já limpou as ocorrências e vai avançar o relógio), que é quando a
    // capacidade vale 0. A perda da capacidade do PS sem pedido pendente
    // (updateServers) não é esgotamento: nada foi executado.
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& task = s.tasks[static_cast<std::size_t>(i)];
        if (usesBudget(task) && budgetBefore[static_cast<std::size_t>(i)] > 0 && task.serverBudget == 0) {
            s.occurrences.push_back(Occurrence{OccurrenceType::BudgetExhausted, i, -1,
                                               "capacidade 0 de " + std::to_string(task.duration)});
            // SS sem capacidade: o intervalo em que ela foi consumida termina
            // aqui e a reposição é agendada (D66). Se a capacidade voltar com
            // o nível ainda ativo, começa um intervalo novo, com início no
            // instante em que ela voltou (Sprunt et al. [SSL89]).
            if (task.server == ServerType::SS) closeSsInterval(task);
        }
    }
}

// Registra uma ocorrência no instante atual; o Gantt a desenha em x = s.tick [A2.2].
static void addOccurrence(SystemSnapshot& s, OccurrenceType type, int taskIndex, int cpuIndex,
                          const std::string& note = "") {
    s.occurrences.push_back(Occurrence{type, taskIndex, cpuIndex, note});
}

// Passo 1: conclusões. Ocorrência com tempo restante 0 terminou neste instante.
// Vem antes das perdas de prazo: quem termina no próprio prazo não perde (D9).
void finishActivations(SystemSnapshot& s) {
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& t = s.tasks[i];
        if (t.jobs.empty() || t.jobs.front().remaining > 0) continue;

        // Termination marca o fim de uma ocorrência (Q5), com a CPU em que executou.
        addOccurrence(s, OccurrenceType::Termination, i, t.cpu);
        t.jobs.erase(t.jobs.begin());
        t.completed++;
        // A aperiódica fica presa ao servidor só até concluir a ocorrência
        // (R5); a próxima ocorrência da esporádica volta à fila de aperiódicas.
        t.servedBy = -1;
        if (t.cpu >= 0) {               // libera a CPU; lastCpu guarda a afinidade (D10)
            s.cpus[t.cpu].taskIndex = -1;
            t.lastCpu = t.cpu;
            t.cpu = -1;
        }

        if (!t.jobs.empty()) {
            t.state = TaskState::Ready;     // há ocorrência enfileirada (D5)
        } else if (t.released >= activationLimit(t)) {
            // Concluiu a última ocorrência: a 10ª da periódica [A4.4] (D6), a
            // única da aperiódica, que "terminou e será excluída" (Q5), ou a do
            // último instante da esporádica.
            t.state = TaskState::Terminated;
            t.finishTime = s.tick;
            addOccurrence(s, OccurrenceType::TaskFinished, i, -1);
        } else {
            t.state = TaskState::Dormant;   // espera a próxima ativação sem disputar CPU (D1)
        }
    }
}

// ---------------------------------------------------------------------------
// Servidores (Etapa B2) [B2, B2.1, B2.2] (D39–D47)
// Regras do capítulo §2.8.1 com as respostas do professor (R3–R9):
//  - BS: sem capacidade; executa aperiódicas só nas CPUs que nenhuma outra
//    tarefa quis (prioridade abaixo de todas) (R3, D42);
//  - PS: capacidade cheia a cada ativação; sem aperiódica pendente, perde o
//    que sobrou até a próxima ativação (D43);
//  - DS: capacidade cheia a cada ativação, sem acumular; preserva a
//    capacidade durante o período (D44);
//  - SS: repõe em início do intervalo ativo + T_s exatamente o que consumiu
//    no intervalo (R9, D45); o intervalo ativo segue o capítulo (D66).
// PS, DS e SS são tarefas periódicas comuns para o escalonador (R4) e
// atendem várias aperiódicas ao mesmo tempo, uma por CPU, gastando uma
// capacidade global (R7, R8).
// ---------------------------------------------------------------------------

// Ordem da fila de prontos (D3, como no A): ativação da ocorrência corrente e,
// em empate, índice. O BS pronto (esperando uma CPU livre) não tem ocorrência
// (D42): vale o ingresso dele.
static bool releasedBefore(const SystemSnapshot& s, int a, int b) {
    auto releaseOf = [&s](int i) {
        const Task& t = s.tasks[i];
        return t.jobs.empty() ? t.arrival : t.jobs.front().release;
    };
    const Tick ra = releaseOf(a);
    const Tick rb = releaseOf(b);
    return ra != rb ? ra < rb : a < b;
}

// Ordem da fila de aperiódicas (D34) e dentro de cada servidor (R6): com
// prazo, por prazo absoluto (EDF); sem prazo, FIFO por ativação (resposta do
// professor sobre a §2.8.2). Uma chave só cobre os dois casos: as sem prazo
// têm NO_DEADLINE, ficam depois das com prazo e empatam entre si, e o empate
// cai na ativação (FIFO) e no índice.
static bool aperiodicQueueBefore(const SystemSnapshot& s, int a, int b) {
    const Tick da = s.tasks[a].jobs.front().absDeadline;
    const Tick db = s.tasks[b].jobs.front().absDeadline;
    return da != db ? da < db : releasedBefore(s, a, b);
}

// Aperiódicas que o servidor 'server' pode executar agora, em ordem R6: as
// presas a ele e as livres que nenhum servidor despachado antes, neste
// instante, já retirou ('taken'). Só entram as prontas ou executando: uma
// aperiódica suspensa pelo usuário espera, mesmo presa (R5).
static std::vector<int> serverWork(const SystemSnapshot& s, int server, const std::vector<bool>& taken) {
    std::vector<int> work;
    for (int j = 0; j < static_cast<int>(s.tasks.size()); ++j) {
        const Task& a = s.tasks[j];
        if (a.ignored || !isAperiodicKind(a)) continue;
        if (a.state != TaskState::Ready && a.state != TaskState::Running) continue;
        if (a.servedBy == server || (a.servedBy == -1 && !taken[static_cast<std::size_t>(j)])) work.push_back(j);
    }
    std::sort(work.begin(), work.end(), [&s](int a, int b) { return aperiodicQueueBefore(s, a, b); });
    return work;
}

// "Pedido pendente" do servidor (o PS perde a capacidade sem ele, D43):
// aperiódica presa a ele que ainda não terminou, ou livre e pronta na fila de
// aperiódicas.
static bool hasPendingRequest(const SystemSnapshot& s, int server) {
    for (const Task& a : s.tasks) {
        if (a.ignored || !isAperiodicKind(a) || a.state == TaskState::Terminated) continue;
        if (a.servedBy == server) return true;
        if (a.servedBy == -1 && (a.state == TaskState::Ready || a.state == TaskState::Running)) return true;
    }
    return false;
}

// O servidor pode terminar? PERGUNTA EM ABERTO Q-B9: pelo A4.4 uma periódica
// termina após 10 ativações, mas um servidor que parasse aí deixaria
// aperiódicas sem atendimento. Padrão adotado (D47), único ponto de decisão:
// o servidor termina depois de pelo menos 10 ativações (o BS não tem
// ativações, R3) E quando não há aperiódica/esporádica pendente ou futura
// que ele possa atender: livre (na fila, ainda por chegar, entre duas
// ocorrências da esporádica, suspensa) ou presa a ele. Quem chama decide o
// instante: PS/DS/SS só numa fronteira de período (releaseActivations), o BS
// a qualquer instante (updateServers).
static bool serverCanFinish(const SystemSnapshot& s, int server) {
    const Task& t = s.tasks[server];
    if (t.server != ServerType::BS && t.released < PERIODIC_ACTIVATION_LIMIT) return false;
    for (const Task& a : s.tasks) {
        if (a.ignored || !isAperiodicKind(a) || a.state == TaskState::Terminated) continue;
        if (a.servedBy == -1 || a.servedBy == server) return false;
    }
    return true;
}

// Encerra o servidor (D47): Terminated + TaskFinished, como uma periódica que
// concluiu a última ocorrência [A4.4]. Não há aperiódica presa a ele
// (serverCanFinish garantiu).
static void finishServer(SystemSnapshot& s, int server) {
    Task& t = s.tasks[server];
    t.jobs.clear();
    t.state = TaskState::Terminated;
    t.finishTime = s.tick;
    addOccurrence(s, OccurrenceType::TaskFinished, server, -1, "sem aperiódicas a atender");
}

// Solta as aperiódicas presas ao servidor (ele foi removido ou encerrado pelo
// usuário): voltam livres, para outro servidor ou, sem servidor, para a fila
// de prontos (R2). A que estava numa CPU sai dela; o despacho do instante
// decide de novo quem executa.
static void releaseHeldAperiodics(SystemSnapshot& s, int server) {
    for (Task& a : s.tasks) {
        if (a.servedBy != server) continue;
        a.servedBy = -1;
        if (a.state == TaskState::Running) {
            s.cpus[a.cpu].taskIndex = -1;
            a.lastCpu = a.cpu;
            a.cpu = -1;
            a.state = TaskState::Ready;
        }
    }
}

void updateServers(SystemSnapshot& s) {
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& t = s.tasks[i];
        if (t.ignored || !isServer(t) || t.state == TaskState::Terminated) continue;

        if (t.server == ServerType::BS) {
            // BS (R3, D42): sem ativações nem capacidade. Entra no sistema no
            // ingresso (um Arrival) e termina quando não há mais aperiódica
            // para ele (Q-B9). O estado de execução é decidido no despacho.
            if (t.state == TaskState::NotArrived) {
                if (s.tick < t.arrival) continue;
                t.state = TaskState::Dormant;
                addOccurrence(s, OccurrenceType::Arrival, i, -1, "servidor de background");
            }
            if (serverCanFinish(s, i)) finishServer(s, i);
            continue;
        }
        if (t.state == TaskState::NotArrived) continue;  // antes da 1ª ativação: capacidade inicial cheia

        const Tick capacity = t.duration;  // C_s [B2.1]
        const bool activatedNow = !t.jobs.empty() && t.jobs.front().release == s.tick;
        const bool pending = hasPendingRequest(s, i);
        switch (t.server) {
        case ServerType::PS:
            // Capacidade cheia na ativação; sem pedido pendente (na ativação
            // ou porque a fila esvaziou no meio do período), "se suspende" e
            // perde o que sobrou até a próxima ativação (cap. §2.8.1, D43).
            if (activatedNow) t.serverBudget = capacity;
            if (!pending) t.serverBudget = 0;
            break;
        case ServerType::DS:
            // Volta ao máximo a cada ativação, sem acumular; no resto do
            // período a capacidade fica guardada (cap. §2.8.1, D44).
            if (activatedNow) t.serverBudget = capacity;
            break;
        case ServerType::SS:
            // Aplica as reposições que vencem agora (nunca acima de C_s), com
            // o ícone de reposição no Gantt [RG3] (D65). A ativação do SS não
            // repõe nada (capítulo §2.8.1). O intervalo ativo, que decide
            // quando e quanto repor, é aberto e fechado depois do despacho
            // (updateSporadicIntervals) e quando a capacidade acaba
            // (runOneTick) (D66).
            for (std::size_t r = 0; r < t.ssReplenishments.size();) {
                if (t.ssReplenishments[r].at <= s.tick) {
                    t.serverBudget = std::min(capacity, t.serverBudget + t.ssReplenishments[r].amount);
                    addOccurrence(s, OccurrenceType::BudgetReplenished, i, -1,
                                  "+" + std::to_string(t.ssReplenishments[r].amount) + ": capacidade " +
                                      std::to_string(t.serverBudget) + " de " + std::to_string(capacity));
                    t.ssReplenishments.erase(t.ssReplenishments.begin() + static_cast<std::ptrdiff_t>(r));
                } else {
                    ++r;
                }
            }
            break;
        default:
            break;
        }

        // Disputa CPU (Ready) só quem tem capacidade e aperiódica executável;
        // senão fica ocioso (Dormant) e não ocupa CPU (D46). Running continua
        // Running: o despacho decide se ainda executa.
        if (t.state == TaskState::Suspended) continue;
        std::vector<bool> none(s.tasks.size(), false);
        const bool canRun = t.serverBudget > 0 && !serverWork(s, i, none).empty();
        if (canRun && t.state == TaskState::Dormant) t.state = TaskState::Ready;
        if (!canRun && (t.state == TaskState::Ready || t.state == TaskState::Running)) t.state = TaskState::Dormant;
    }
}

// Próxima ativação depois da que acabou de acontecer. Periódica: um período
// depois. Esporádica: ingresso + próximo instante da lista [B1.3]. Aperiódica:
// não há outra (activationLimit = 1), então o valor fica como está.
static Tick nextReleaseAfter(const Task& t) {
    if (t.kind == TaskKind::Sporadic) {
        const std::size_t next = static_cast<std::size_t>(t.released);
        return next < t.sporadicOffsets.size() ? t.arrival + t.sporadicOffsets[next] : t.nextRelease;
    }
    if (t.kind == TaskKind::Aperiodic) return t.nextRelease;
    return t.nextRelease + t.period;
}

// Passo 2: ativações. Cada ativação cria uma ocorrência com prazo absoluto =
// ativação + prazo [A3.3] (sem prazo: NO_DEADLINE, D32). Se a anterior ainda
// não terminou, a nova é enfileirada (D5). Vale para os três tipos: a
// periódica a cada período, a aperiódica uma vez no ingresso [B1.2] e a
// esporádica em ingresso + cada instante da lista [B1.3].
void releaseActivations(SystemSnapshot& s) {
    const bool serverPresent = hasServer(s.tasks);  // define a fila de destino (D34, D35)
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& t = s.tasks[i];
        if (t.ignored || t.state == TaskState::Terminated) continue;  // não simulada (D31) ou encerrada
        if (t.server == ServerType::BS) continue;  // BS: sem ativações (R3); chegada em updateServers
        if (isServer(t)) {
            // PS/DS/SS: tarefa periódica comum (R4), mas cada ativação
            // substitui a anterior (não há ocorrência enfileirada: a
            // ocorrência só marca o período e o prazo do EDF) (D46). Ativa
            // além da 10ª enquanto houver aperiódica para ele (Q-B9, D47).
            if (t.nextRelease != s.tick) continue;
            if (t.released >= PERIODIC_ACTIVATION_LIMIT && serverCanFinish(s, i)) {
                finishServer(s, i);
                continue;
            }
            const Tick deadline = t.deadline > 0 ? t.deadline : t.period;
            t.jobs.assign(1, Job{s.tick, s.tick + deadline, t.duration, t.duration, false});
            // Seta de chegada (D72): na PS e no DS cada ativação repõe a
            // capacidade, um evento visível; no SS a ativação só marca o
            // período e o prazo do EDF (a capacidade volta pela reposição,
            // que tem ícone próprio, D65), então só o ingresso dele aparece.
            if (t.server != ServerType::SS) {
                addOccurrence(s, OccurrenceType::Arrival, i, -1, "ativação do servidor: repõe a capacidade");
            } else if (t.released == 0) {
                addOccurrence(s, OccurrenceType::Arrival, i, -1, "ingresso do Sporadic Server");
            }
            t.released++;
            t.nextRelease += t.period;
            if (t.state == TaskState::NotArrived) t.state = TaskState::Dormant;  // updateServers decide se fica pronto
            continue;
        }
        if (t.released >= activationLimit(t) || t.nextRelease != s.tick) continue;

        const bool queued = !t.jobs.empty();
        const Tick absDeadline = t.deadline > 0 ? s.tick + t.deadline : NO_DEADLINE;
        t.jobs.push_back(Job{s.tick, absDeadline, t.duration, t.duration, false});
        t.released++;
        t.nextRelease = nextReleaseAfter(t);
        // Arrival a cada ativação: a ocorrência entra na fila de prontos (Q5)
        // [A2.2]; com servidor, a aperiódica/esporádica entra na fila de
        // aperiódicas [B1.1] e a nota registra isso.
        std::string note = usesAperiodicQueue(t, serverPresent) ? "fila de aperiódicas" : "";
        if (queued) note += note.empty() ? "enfileirada" : ", enfileirada";
        addOccurrence(s, OccurrenceType::Arrival, i, -1, note);

        // Ready e Running só ganham trabalho; Suspended continua suspensa.
        if (t.state == TaskState::NotArrived || t.state == TaskState::Dormant) {
            t.state = TaskState::Ready;
        }
    }
}

// Passo 3: perdas de prazo. Prazo absoluto atingido com execução pendente é
// registrado uma vez por ocorrência (D9); a tarefa continua executando [A3.3].
void checkDeadlines(SystemSnapshot& s) {
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& t = s.tasks[i];
        // O servidor não tem execução própria a cumprir: o prazo da ocorrência
        // dele só ordena o EDF (R4) e nunca é "perdido" (D46).
        if (isServer(t)) continue;
        for (Job& job : t.jobs) {
            // '<=' em vez de '==': uma edição de prazo (SetDeadline) pode
            // deixar o prazo absoluto antes do instante atual.
            if (job.absDeadline <= s.tick && job.remaining > 0 && !job.missed) {
                job.missed = true;
                t.deadlineMisses++;
                addOccurrence(s, OccurrenceType::DeadlineMiss, i, t.cpu);
            }
        }
    }
}

// O nível de prioridade do SS 'ss' está ocupado neste instante? Sim se todas
// as CPUs executam tarefas de prioridade maior ou igual à dele (D66). A
// aperiódica conta com a prioridade do servidor que a executa; a do BS, com a
// prioridade mais baixa (R3). A prioridade vem do próprio escalonador do
// instante (RM, EDF ou outro do registro [A4.2]): o SS entra numa cópia do
// estado como se estivesse pronto, só para saber em que grupo ele ficaria.
static bool levelBusy(const SystemSnapshot& s, int ss, SchedulerFn scheduler) {
    for (const CPU& cpu : s.cpus) {
        if (cpu.taskIndex < 0) return false;  // CPU livre: o nível não está ocupado
    }
    if (scheduler == nullptr) return false;
    SystemSnapshot probe = s;
    probe.tasks[static_cast<std::size_t>(ss)].state = TaskState::Ready;
    const PriorityGroups groups = scheduler(probe);
    std::vector<std::size_t> rank(s.tasks.size(), groups.size());  // fora dos grupos = abaixo de todos
    for (std::size_t g = 0; g < groups.size(); ++g) {
        for (int i : groups[g]) rank[static_cast<std::size_t>(i)] = g;
    }
    for (const CPU& cpu : s.cpus) {
        const Task& running = s.tasks[static_cast<std::size_t>(cpu.taskIndex)];
        const int owner = running.servedBy >= 0 ? running.servedBy : cpu.taskIndex;
        if (rank[static_cast<std::size_t>(owner)] > rank[static_cast<std::size_t>(ss)]) return false;
    }
    return true;
}

// Intervalo ativo de cada Sporadic Server, depois do despacho (D66). Capítulo
// §2.8.1: "uma prioridade pi é dita em um intervalo ativo quando pi <= ps",
// ps = prioridade em execução no processador. Com 1 CPU, o SS está ativo
// quando ele próprio executa ou quando executa uma tarefa mais prioritária
// (Fig. 2.17: em t = 0 a execução de A já abre um intervalo do SS). Com
// várias CPUs, a generalização é: o SS executa em alguma CPU, ou todas as
// CPUs estão com tarefas de prioridade >= à dele (levelBusy). O intervalo
// abre quando o SS fica ativo com capacidade > 0 e fecha quando deixa de
// estar ativo; a capacidade que acaba também fecha o intervalo (runOneTick).
// Com pedido pendente e capacidade o SS sempre está ativo (ou executa, ou
// perdeu as CPUs para tarefas de prioridade >= à dele), então o exemplo do
// professor (R9) continua igual.
static void updateSporadicIntervals(SystemSnapshot& s, SchedulerFn scheduler) {
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        Task& t = s.tasks[static_cast<std::size_t>(i)];
        if (t.ignored || t.server != ServerType::SS || t.state == TaskState::NotArrived) continue;
        const bool alive = t.state != TaskState::Terminated && t.state != TaskState::Suspended;
        const bool active = alive && (t.state == TaskState::Running || levelBusy(s, i, scheduler));
        if (active && t.ssIntervalStart < 0 && t.serverBudget > 0) {
            t.ssIntervalStart = s.tick;
            t.ssConsumed = 0;
        } else if (!active && t.ssIntervalStart >= 0) {
            closeSsInterval(t);
        }
    }
}

std::vector<Slot> chooseTasks(const SystemSnapshot& s, const PriorityGroups& groups) {
    std::vector<Slot> slots;
    int slotsLeft = static_cast<int>(s.cpus.size());
    // Aperiódicas livres já retiradas por um servidor neste instante: cada
    // uma vai para um servidor só (retirada exclusiva, B2.2). Quem é
    // despachado primeiro, na ordem do escalonador, retira primeiro (D41).
    std::vector<bool> taken(s.tasks.size(), false);

    // Aperiódicas que o servidor executa agora: até min(k, c) CPUs, as k
    // primeiras na ordem R6, limitadas pela capacidade c (R7, R8) e pelas
    // CPUs livres. O BS não tem capacidade: só as CPUs livres limitam (R3).
    auto serverPicks = [&](int server, int limit, const std::vector<bool>& takenNow) {
        std::vector<int> work = serverWork(s, server, takenNow);
        const Task& t = s.tasks[static_cast<std::size_t>(server)];
        std::size_t n = std::min(work.size(), static_cast<std::size_t>(std::max(0, limit)));
        if (usesBudget(t)) n = std::min(n, static_cast<std::size_t>(std::max<Tick>(0, t.serverBudget)));
        work.resize(n);
        return work;
    };
    // Põe a tarefa i nas CPUs: uma CPU, ou as aperiódicas do servidor.
    auto place = [&](int i, bool drawn) {
        if (isServer(s.tasks[static_cast<std::size_t>(i)])) {
            for (int a : serverPicks(i, slotsLeft, taken)) {
                taken[static_cast<std::size_t>(a)] = true;
                slots.push_back(Slot{a, i, drawn});
                --slotsLeft;
            }
        } else {
            slots.push_back(Slot{i, -1, drawn});
            --slotsLeft;
        }
    };

    for (const std::vector<int>& group : groups) {
        if (slotsLeft == 0) break;

        // CPUs que o grupo pede: 1 por tarefa; o servidor pede uma por
        // aperiódica que pode executar (calculado em sequência, porque uma
        // aperiódica livre só serve a um servidor).
        int demand = 0;
        std::vector<bool> scratch = taken;
        for (int i : group) {
            if (!isServer(s.tasks[static_cast<std::size_t>(i)])) { ++demand; continue; }
            for (int a : serverPicks(i, static_cast<int>(s.cpus.size()), scratch)) {
                scratch[static_cast<std::size_t>(a)] = true;
                ++demand;
            }
        }

        if (demand <= slotsLeft) {
            // O grupo cabe inteiro nas CPUs livres: sem sorteio.
            for (int i : group) place(i, false);
        } else {
            // Empate que não cabe nas CPUs livres: sorteio, critério (5) do A4.3,
            // pelo hash sem estado (D14). O índice desempata colisões de hash.
            std::vector<int> order = group;
            std::sort(order.begin(), order.end(), [&s](int a, int b) {
                uint64_t ha = tieHash(s.seed, s.tick, a);
                uint64_t hb = tieHash(s.seed, s.tick, b);
                return ha != hb ? ha < hb : a < b;
            });
            // Só há sorteio de verdade com duas ou mais tarefas no grupo (D71):
            // um servidor sozinho que pede mais CPUs do que sobram não
            // disputa com ninguém, só fica com as CPUs livres.
            const bool tie = group.size() > 1;
            for (int i : order) {
                if (slotsLeft == 0) break;
                place(i, tie);
            }
            slotsLeft = 0;
        }
    }

    // BS: prioridade abaixo de todas, fora do escalonador; só as CPUs que
    // sobraram (R3, D42). Vários BS: na ordem do índice (determinística).
    for (int i = 0; i < static_cast<int>(s.tasks.size()) && slotsLeft > 0; ++i) {
        const Task& t = s.tasks[static_cast<std::size_t>(i)];
        if (t.ignored || t.server != ServerType::BS) continue;
        if (t.state != TaskState::Ready && t.state != TaskState::Running && t.state != TaskState::Dormant) continue;
        place(i, false);
    }
    return slots;
}

// Passos 5 e 6: despacho. 'slots' são as CPUs ocupadas em [tick, tick+1).
void dispatch(SystemSnapshot& s, const std::vector<Slot>& slots) {
    const int taskCount = static_cast<int>(s.tasks.size());
    const int cpuCount = static_cast<int>(s.cpus.size());
    std::vector<bool> isChosen(static_cast<std::size_t>(taskCount), false);
    std::vector<int> serving(static_cast<std::size_t>(taskCount), 0);   // CPUs de cada servidor
    std::vector<bool> serverDrawn(static_cast<std::size_t>(taskCount), false);
    for (const Slot& slot : slots) {
        isChosen[static_cast<std::size_t>(slot.task)] = true;
        if (slot.server >= 0) {
            ++serving[static_cast<std::size_t>(slot.server)];
            if (slot.drawn) serverDrawn[static_cast<std::size_t>(slot.server)] = true;
            // Retirada exclusiva [B2.2]: a aperiódica sai da fila de
            // aperiódicas e fica presa a este servidor até concluir (R5).
            s.tasks[static_cast<std::size_t>(slot.task)].servedBy = slot.server;
        }
    }

    // (a) Preempção: executava numa CPU e não foi escolhida. Volta a Ready e
    // libera a CPU. O servidor não ocupa CPU (D39): o estado dele é decidido
    // depois. Aperiódica que para é a que o servidor não pôde mais executar
    // (perdeu a CPU ou a capacidade): continua presa a ele (R5).
    for (int i = 0; i < taskCount; ++i) {
        Task& t = s.tasks[i];
        if (t.state != TaskState::Running || isChosen[static_cast<std::size_t>(i)] || isServer(t)) continue;
        addOccurrence(s, OccurrenceType::Preemption, i, t.cpu,
                      t.servedBy >= 0 ? "espera o servidor " + s.tasks[t.servedBy].id : "");
        s.cpus[t.cpu].taskIndex = -1;
        t.lastCpu = t.cpu;
        t.cpu = -1;
        t.state = TaskState::Ready;
        t.preemptions++;
    }

    // (b) Escolhida que já executa fica na mesma CPU (D10). (c) Escolhida nova
    // vai para uma CPU livre, em duas passadas: primeiro as que podem voltar à
    // última CPU usada; depois as demais, na CPU livre de menor índice. Assim
    // uma tarefa sem afinidade não ocupa a CPU de outra e não força migração.
    auto start = [&](const Slot& slot, int c) {
        const int i = slot.task;
        Task& t = s.tasks[i];
        CPU& cpu = s.cpus[c];
        cpu.taskIndex = i;
        cpu.quantumUsed = 0;
        t.cpu = c;
        t.state = TaskState::Running;
        if (t.firstStart < 0) t.firstStart = s.tick;
        addOccurrence(s, OccurrenceType::Dispatch, i, c,
                      slot.server >= 0 ? "servidor " + s.tasks[slot.server].id : "");
        if (t.lastCpu != -1 && t.lastCpu != c) {
            addOccurrence(s, OccurrenceType::Migration, i, c);
            t.migrations++;
        }
        // Ícone de sorteio quando a escolhida (re)começa [A4.3]; se o sorteio
        // escolheu um servidor, o ícone fica na linha do servidor (abaixo).
        if (slot.drawn && slot.server < 0) addOccurrence(s, OccurrenceType::TieBreakDraw, i, c);
    };
    std::vector<Slot> waiting;  // escolhidas sem a CPU de afinidade livre
    for (const Slot& slot : slots) {
        Task& t = s.tasks[slot.task];
        if (t.state == TaskState::Running) continue;  // (b)
        if (t.lastCpu >= 0 && t.lastCpu < cpuCount && s.cpus[t.lastCpu].taskIndex == -1) {
            start(slot, t.lastCpu);
        } else {
            waiting.push_back(slot);
        }
    }
    for (const Slot& slot : waiting) {
        int c = 0;
        while (c < cpuCount && s.cpus[c].taskIndex != -1) ++c;
        if (c == cpuCount) break;  // defensivo: chooseTasks escolhe no máximo uma tarefa por CPU
        start(slot, c);
    }

    // Estado dos servidores (D46): executa (Running) se alguma aperiódica dele
    // está numa CPU; senão espera CPU (Ready) se ainda tem capacidade e
    // aperiódica executável, ou fica ocioso (Dormant). Perder as CPUs tendo
    // trabalho e capacidade é uma preempção do servidor.
    std::vector<bool> none(static_cast<std::size_t>(taskCount), false);
    for (int i = 0; i < taskCount; ++i) {
        Task& t = s.tasks[i];
        if (t.ignored || !isServer(t)) continue;
        if (t.state != TaskState::Ready && t.state != TaskState::Running && t.state != TaskState::Dormant) continue;
        const bool wasRunning = t.state == TaskState::Running;
        if (serving[static_cast<std::size_t>(i)] > 0) {
            if (!wasRunning && t.firstStart < 0) t.firstStart = s.tick;
            if (!wasRunning && serverDrawn[static_cast<std::size_t>(i)]) {
                addOccurrence(s, OccurrenceType::TieBreakDraw, i, -1);
            }
            t.state = TaskState::Running;
            continue;
        }
        const bool canRun = (!usesBudget(t) || t.serverBudget > 0) && !serverWork(s, i, none).empty();
        t.state = canRun ? TaskState::Ready : TaskState::Dormant;
        if (wasRunning && canRun) {
            addOccurrence(s, OccurrenceType::Preemption, i, -1);
            t.preemptions++;
        }
    }

    // (d) CPU sem tarefa é desligada; CPU desligada que recebe tarefa é religada
    // [A1.2]. Só as transições geram ocorrência.
    for (int c = 0; c < cpuCount; ++c) {
        CPU& cpu = s.cpus[c];
        const bool busy = cpu.taskIndex != -1;
        if (!busy && cpu.on) {
            cpu.on = false;
            addOccurrence(s, OccurrenceType::CpuOff, -1, c);
        } else if (busy && !cpu.on) {
            cpu.on = true;
            addOccurrence(s, OccurrenceType::CpuOn, -1, c);
        }
    }

    // Passo 6: filas globais, recalculadas a cada instante a partir dos
    // estados. Pronta vai para a fila de prontos [A1.2]; com servidor no
    // sistema, a aperiódica/esporádica pronta e livre vai para a fila de
    // aperiódicas, separada, para não interferir nas periódicas [B1.1] (D34).
    // A presa a um servidor não está em fila global: só ele a atende (B2.2).
    const bool serverPresent = hasServer(s.tasks);
    s.readyQueue.clear();
    s.aperiodicQueue.clear();
    for (int i = 0; i < taskCount; ++i) {
        const Task& t = s.tasks[i];
        if (t.state != TaskState::Ready) continue;
        if (!usesAperiodicQueue(t, serverPresent)) {
            s.readyQueue.push_back(i);
        } else if (t.servedBy == -1) {
            s.aperiodicQueue.push_back(i);
        }
    }
    std::sort(s.readyQueue.begin(), s.readyQueue.end(),
              [&s](int a, int b) { return releasedBefore(s, a, b); });
    std::sort(s.aperiodicQueue.begin(), s.aperiodicQueue.end(),
              [&s](int a, int b) { return aperiodicQueueBefore(s, a, b); });
}

// ---------------------------------------------------------------------------
// Edição manual [A1.5.2, A3.1, A3.4] (design.md §9, D15, D28)
// ---------------------------------------------------------------------------

// Nome do estado em português, para as mensagens de recusa.
static std::string stateText(TaskState state) {
    switch (state) {
        case TaskState::NotArrived: return "ainda não ingressou";
        case TaskState::Ready:      return "está pronta";
        case TaskState::Running:    return "está executando";
        case TaskState::Dormant:    return "está dormente (esperando a próxima ativação)";
        case TaskState::Suspended:  return "está suspensa";
        case TaskState::Terminated: return "já terminou";
    }
    return "";
}

// Tira a tarefa da CPU sem registrar ocorrência (suspender e encerrar).
static void releaseCpu(SystemSnapshot& s, Task& t) {
    if (t.cpu >= 0) {
        s.cpus[t.cpu].taskIndex = -1;
        t.lastCpu = t.cpu;
        t.cpu = -1;
    }
}

// Valida a tarefa nova com as regras do arquivo [A3.3] (D18): monta um texto
// com as tarefas atuais mais a nova, lê com readConfig e considera só as
// mensagens da última linha. Id duplicado, números, cor e prazo padrão seguem
// assim exatamente o parser. readConfig, e não parseConfig, porque o teste de
// escalonabilidade do AddTask é feito à parte, contra o estado atual (D54,
// D58): o arquivo remontado teria tarefas já terminadas.
static EditResult checkNewTask(const SystemSnapshot& s, const Task& candidate, Task& out) {
    // ';' ou quebra de linha mudariam a divisão do texto montado em campos e linhas.
    if (candidate.id.find_first_of(";\r\n") != std::string::npos ||
        candidate.color.find_first_of(";\r\n") != std::string::npos) {
        return {false, "O id e a cor não podem conter ';' nem quebra de linha."};
    }
    if (candidate.rawEvents.find_first_of("\r\n") != std::string::npos) {
        return {false, "A lista de eventos não pode conter quebra de linha."};
    }
    Config config;
    config.algorithm = s.algorithm;
    config.quantum = s.quantum;
    config.cpuCount = std::max(1, std::min(MAX_CPUS, static_cast<int>(s.cpus.size())));
    config.tasks = s.tasks;
    config.tasks.push_back(candidate);
    const ParseResult parsed = parser::readConfig(parser::serializeConfig(config));

    // A tarefa nova é a última linha do arquivo montado.
    const std::string prefix = "Linha " + std::to_string(config.tasks.size() + 1) + ": ";
    auto fromNewLine = [&prefix](const std::vector<std::string>& messages) {
        std::string joined;
        for (const std::string& m : messages) {
            std::size_t at = m.find(prefix);
            if (at == std::string::npos) continue;
            if (!joined.empty()) joined += " ";
            joined += "Nova tarefa: " + m.substr(at + prefix.size());
        }
        return joined;
    };
    const std::string errors = fromNewLine(parsed.errors);
    if (!errors.empty()) return {false, errors};

    out = parsed.config.tasks.back();  // campos já normalizados pelo parser
    return {true, fromNewLine(parsed.warnings)};
}

EditResult applyEditTo(SystemSnapshot& s, const Edit& e) {
    auto refuse = [](const std::string& why) { return EditResult{false, why}; };
    const Tick now = s.tick;
    const long long v = e.value;
    std::string note;     // texto da ocorrência ManualEdit
    std::string warning;  // aviso devolvido junto com ok = true
    int target = e.taskIndex;

    // Edição de tarefa: a tarefa precisa existir e ser simulada.
    const bool onTask = e.kind != EditKind::SetAlgorithm && e.kind != EditKind::SetCpuCount &&
                        e.kind != EditKind::SetQuantum && e.kind != EditKind::SetSeed &&
                        e.kind != EditKind::AddTask;
    Task* t = nullptr;
    if (onTask) {
        if (e.taskIndex < 0 || e.taskIndex >= static_cast<int>(s.tasks.size())) {
            return refuse("Tarefa inexistente (índice " + std::to_string(e.taskIndex) + ").");
        }
        t = &s.tasks[e.taskIndex];
        if (t->ignored) {
            return refuse("A tarefa '" + t->id + "' não é simulada (" + t->ignoredReason + ").");
        }
    }
    const std::string name = t ? "A tarefa '" + t->id + "'" : "";
    // Servidores (D48): as edições sem sentido para eles são recusadas com o
    // motivo [A3.4]. O BS segue o capítulo: duração, período e prazo não
    // limitam nada (R3), então mudá-los não teria efeito.
    if (t && isServer(*t)) {
        if (e.kind == EditKind::SetRemaining) {
            return refuse(name + " é um servidor: ele não tem tempo de execução próprio, só executa aperiódicas. "
                          "A capacidade dele é reposta pela política do servidor; para mudá-la, edite a duração.");
        }
        if (e.kind == EditKind::ActivateNow) {
            return refuse(name + " é um servidor: a ativação dele repõe a capacidade e segue o período; "
                          "antecipá-la mudaria a política do servidor.");
        }
        if (t->server == ServerType::BS &&
            (e.kind == EditKind::SetDuration || e.kind == EditKind::SetPeriod || e.kind == EditKind::SetDeadline)) {
            return refuse(name + " é um Background Server: como no capítulo, ele não tem capacidade nem período "
                          "(executa aperiódicas só nas CPUs livres), então duração, período e prazo não mudam nada.");
        }
    }
    // Faixa dos parâmetros de tempo: a mesma do arquivo (design.md §8).
    auto checkRange = [&](const std::string& field, long long low) -> std::string {
        if (v < low || v > MAX_FIELD_VALUE) {
            return "O valor de '" + field + "' deve ser um inteiro entre " + std::to_string(low) +
                   " e " + std::to_string(MAX_FIELD_VALUE) + " (recebido: " + std::to_string(v) + ").";
        }
        return "";
    };

    switch (e.kind) {
    case EditKind::SetRemaining: {
        if (t->jobs.empty()) {
            return refuse(name + " não tem ocorrência pendente (" + stateText(t->state) + "); não há tempo restante para alterar.");
        }
        Job& job = t->jobs.front();
        if (v < 1 || v > job.duration) {
            return refuse("O tempo restante deve ficar entre 1 e " + std::to_string(job.duration) +
                          " (duração da ocorrência corrente). Para concluir a tarefa, use 'Forçar término'.");
        }
        job.remaining = v;
        note = "tempo restante de '" + t->id + "' = " + std::to_string(v);
        break;
    }
    case EditKind::Suspend:
        if (t->state != TaskState::Ready && t->state != TaskState::Running && t->state != TaskState::Dormant) {
            return refuse(name + " " + stateText(t->state) + ": só é possível suspender uma tarefa pronta, executando ou dormente.");
        }
        releaseCpu(s, *t);
        t->state = TaskState::Suspended;
        t->blockReason = "manual";
        note = "suspendeu '" + t->id + "'";
        break;
    case EditKind::Resume:
        if (t->state != TaskState::Suspended) {
            return refuse(name + " " + stateText(t->state) + ": só uma tarefa suspensa pode ser retomada.");
        }
        t->state = t->jobs.empty() ? TaskState::Dormant : TaskState::Ready;
        t->blockReason.clear();
        note = "retomou '" + t->id + "'";
        break;
    case EditKind::ForceFinish:
    case EditKind::Remove:
        if (t->state == TaskState::Terminated) {
            return refuse(name + " já terminou; uma tarefa terminada não volta à simulação.");
        }
        releaseCpu(s, *t);
        t->jobs.clear();
        t->state = TaskState::Terminated;
        t->finishTime = now;
        // Servidor removido solta as aperiódicas presas a ele (R2, D48);
        // aperiódica removida deixa de estar presa.
        if (isServer(*t)) releaseHeldAperiodics(s, e.taskIndex);
        t->servedBy = -1;
        if (e.kind == EditKind::ForceFinish) {
            s.occurrences.push_back(Occurrence{OccurrenceType::TaskFinished, e.taskIndex, -1, "término forçado"});
            note = "forçou o término de '" + t->id + "'";
        } else {
            note = "removeu '" + t->id + "' da simulação";
        }
        break;
    case EditKind::ActivateNow:
        // Aperiódica/esporádica: as ativações vêm do arquivo [B1.2, B1.3];
        // antecipar uma esporádica poderia violar o intervalo mínimo (D36).
        if (isAperiodicKind(*t)) {
            return refuse(name + " é aperiódica/esporádica: as ativações dela vêm do ingresso e da lista_eventos e não podem ser antecipadas.");
        }
        if (t->state != TaskState::Dormant) {
            return refuse(name + " " + stateText(t->state) + ": só uma tarefa dormente (esperando a próxima ativação) pode ser ativada agora.");
        }
        if (t->released >= PERIODIC_ACTIVATION_LIMIT) {
            return refuse(name + " já foi ativada " + std::to_string(PERIODIC_ACTIVATION_LIMIT) + " vezes (limite do Projeto A).");
        }
        // A ativação manual antecipa a próxima; o período passa a contar daqui.
        t->jobs.push_back(Job{now, now + t->deadline, t->duration, t->duration, false});
        t->released++;
        t->nextRelease = now + t->period;
        t->state = TaskState::Ready;
        s.occurrences.push_back(Occurrence{OccurrenceType::Arrival, e.taskIndex, -1, "ativação manual"});
        note = "ativou '" + t->id + "' agora";
        break;
    case EditKind::SetArrival: {
        if (t->state != TaskState::NotArrived) {
            return refuse(name + " já ingressou (instante " + std::to_string(t->arrival) + "): o ingresso só pode mudar antes de a tarefa chegar.");
        }
        if (v < now) {
            return refuse("O novo ingresso (" + std::to_string(v) + ") não pode ficar no passado: deve ser >= " + std::to_string(now) + " (instante atual).");
        }
        std::string bad = checkRange("ingresso", 0);
        if (!bad.empty()) return refuse(bad);
        t->arrival = v;
        // Se for agora, a ativação acontece neste instante. Na esporádica os
        // instantes são relativos ao ingresso [B1.3] e mudam junto (D36).
        t->nextRelease = firstRelease(*t);
        note = "ingresso de '" + t->id + "' = " + std::to_string(v);
        break;
    }
    case EditKind::SetDuration: {
        std::string bad = checkRange("duracao", 1);
        if (!bad.empty()) return refuse(bad);
        t->duration = v;  // vale a partir da próxima ocorrência
        note = "duração de '" + t->id + "' = " + std::to_string(v) + " (próximas ocorrências)";
        // Servidor: a duração é a capacidade C_s [B2.1]; a restante nunca
        // fica acima do novo máximo (D48).
        if (usesBudget(*t)) {
            t->serverBudget = std::min(t->serverBudget, v);
            note = "capacidade de '" + t->id + "' = " + std::to_string(v);
        }
        break;
    }
    case EditKind::SetPeriod: {
        // O sinal do período define o tipo (0 aperiódica, < 0 esporádica) e,
        // na esporádica, o intervalo mínimo já validado contra a lista (D36).
        if (isAperiodicKind(*t)) {
            return refuse(name + " é aperiódica/esporádica: o período define o tipo da tarefa e não pode ser alterado durante a simulação. Remova a tarefa e adicione outra.");
        }
        std::string bad = checkRange("periodo", 1);
        if (!bad.empty()) return refuse(bad);
        if (t->released > 0) {
            // Próxima ativação = última + novo período, nunca no passado.
            const Tick lastRelease = t->nextRelease - t->period;
            t->nextRelease = std::max(lastRelease + v, now);
        }
        t->period = v;
        note = "período de '" + t->id + "' = " + std::to_string(v);
        break;
    }
    case EditKind::SetDeadline: {
        std::string bad = checkRange("prazo", 1);
        if (!bad.empty()) return refuse(bad);
        t->deadline = v;
        // Ocorrências pendentes ainda sem perda recebem o novo prazo absoluto.
        for (Job& job : t->jobs) {
            if (!job.missed) job.absDeadline = job.release + v;
        }
        note = "prazo de '" + t->id + "' = " + std::to_string(v);
        break;
    }
    case EditKind::SetColor: {
        std::string color;
        if (!parser::normalizeColor(e.text, color)) {
            return refuse("A cor '" + e.text + "' não está no formato RRGGBB hexadecimal (ex.: F0E0D0).");
        }
        for (const Task& other : s.tasks) {
            if (&other != t && other.color == color) {
                return refuse("A cor " + color + " já é usada pela tarefa '" + other.id + "': cada tarefa precisa de uma cor diferente.");
            }
        }
        if (parser::isTooDarkColor(color)) {
            return refuse("A cor " + color + " é escura demais: o preto indica tarefa suspensa no gráfico.");
        }
        if (parser::isTooLightColor(color)) {
            return refuse("A cor " + color + " é clara demais: no gráfico, a ausência de cor indica tarefa pronta.");
        }
        t->color = color;
        note = "cor de '" + t->id + "' = " + color;
        break;
    }
    case EditKind::SetAlgorithm: {
        if (findScheduler(e.text) == nullptr) {
            std::string names;
            for (const std::string& n : schedulerNames()) names += (names.empty() ? "" : ", ") + n;
            return refuse("Algoritmo de escalonamento desconhecido '" + e.text + "'. Algoritmos disponíveis: " + names + ".");
        }
        std::string upper = e.text;
        for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        s.algorithm = upper;  // vale a partir deste instante [A3.1]
        note = "algoritmo = " + upper;
        break;
    }
    case EditKind::SetCpuCount: {
        if (v < 1 || v > MAX_CPUS) {
            return refuse("O número de CPUs deve ficar entre 1 e " + std::to_string(MAX_CPUS) +
                          " (recebido: " + std::to_string(v) + ").");
        }
        const int count = static_cast<int>(v);
        // Ao reduzir, a tarefa de uma CPU removida volta à fila (preempção).
        for (int c = count; c < static_cast<int>(s.cpus.size()); ++c) {
            const int index = s.cpus[c].taskIndex;
            if (index < 0) continue;
            Task& running = s.tasks[index];
            running.state = TaskState::Ready;
            running.cpu = -1;
            running.lastCpu = c;
            running.preemptions++;
            s.occurrences.push_back(Occurrence{OccurrenceType::Preemption, index, -1, "CPU removida"});
        }
        const int before = static_cast<int>(s.cpus.size());
        s.cpus.resize(static_cast<std::size_t>(count));
        // CPU nova conta como desligada desde o instante 0 (invariante 7:
        // ocupada + desligada = instante); o despacho a liga se receber tarefa.
        for (int c = before; c < count; ++c) {
            s.cpus[c] = CPU();
            s.cpus[c].id = c;
            s.cpus[c].on = false;
            s.cpus[c].ticksOff = now;
        }
        note = "nº de CPUs = " + std::to_string(count);
        break;
    }
    case EditKind::SetQuantum:
        if (v < 0 || v > MAX_QUANTUM) {
            return refuse("O quantum deve ser um inteiro entre 0 e " + std::to_string(MAX_QUANTUM) + ".");
        }
        s.quantum = static_cast<int>(v);
        note = "quantum = " + std::to_string(v);
        break;
    case EditKind::SetSeed:
        if (v < 0) return refuse("A semente do sorteio deve ser um inteiro >= 0.");
        s.seed = static_cast<uint64_t>(v);
        note = "semente = " + std::to_string(v);
        break;
    case EditKind::AddTask: {
        Task added;
        EditResult check = checkNewTask(s, e.newTask, added);
        if (!check.ok) return check;
        // Tarefa que o parser carregaria fora da simulação (esporádica sem
        // instantes ou que viola o intervalo mínimo, D31, D70): no arquivo
        // ela fica listada como ignorada; criada pelo usuário, é recusada.
        if (added.ignored) {
            return refuse("A tarefa '" + added.id + "' não foi adicionada: ela não seria simulada (" +
                          added.ignoredReason + "). " + check.message);
        }
        if (added.arrival < now) {
            return refuse("O ingresso da nova tarefa (" + std::to_string(added.arrival) +
                          ") não pode ficar no passado: deve ser >= " + std::to_string(now) + " (instante atual).");
        }
        // Teste de escalonabilidade [B3] antes de a tarefa entrar (D54): contra
        // as tarefas que ainda ocupam o sistema (não ignoradas, não terminadas),
        // com o algoritmo e o nº de CPUs deste instante. Recusada: nada muda e
        // a mensagem traz U antes, U com ela e o teto [A3.4, A5]. Aceita: a
        // mesma conta vai como aviso, para o usuário ver a avaliação.
        // PERGUNTA EM ABERTO Q-B12: o teste roda também nas outras edições?
        // Padrão adotado (D56): não; só aqui, quando uma tarefa entra.
        const Admission verdict = admit(s.algorithm, static_cast<int>(s.cpus.size()),
                                        systemUtilization(s.tasks), added);
        if (!verdict.accepted) return refuse(verdict.message);
        // Se for agora, é ativada neste instante; a esporádica, em ingresso + 1º instante.
        added.nextRelease = firstRelease(added);
        added.serverBudget = initialBudget(added);  // servidor novo entra com a capacidade cheia
        target = static_cast<int>(s.tasks.size());
        s.tasks.push_back(added);
        warning = check.message.empty() ? verdict.message : check.message + " " + verdict.message;
        note = "adicionou a tarefa '" + added.id + "'";
        break;
    }
    }

    s.occurrences.push_back(Occurrence{OccurrenceType::ManualEdit, onTask || e.kind == EditKind::AddTask ? target : -1, -1, note});
    return {true, warning};
}

// ---------------------------------------------------------------------------
// Simulator
// ---------------------------------------------------------------------------

bool Simulator::load(const Config& config) {
    if (findScheduler(config.algorithm) == nullptr) return false;
    config_ = config;
    history_.clear();
    history_.push_back(initState(config));
    edits_.assign(1, {});
    cursor_ = 0;
    return true;
}

bool Simulator::stepForward() {
    if (cursor_ + 1 < history_.size()) {   // instante já calculado
        cursor_++;
        return true;
    }
    if (isFinished()) return false;        // fim da simulação
    history_.push_back(makeNext(history_[cursor_]));
    edits_.push_back({});
    cursor_++;
    return true;
}

bool Simulator::stepBack() {               // só move o cursor
    if (cursor_ == 0) return false;
    cursor_--;
    return true;
}

void Simulator::reset() {
    history_.resize(1);
    edits_.resize(1);
    cursor_ = 0;
}

RunSummary Simulator::jumpTo(Tick tick, std::size_t maxBytes) {
    if (tick < 0) {
        RunSummary summary;
        summary.finished = isFinished();
        summary.ticks = current().tick;
        summary.message = "O instante deve ser 0 ou maior.";
        return summary;
    }
    // Instante já calculado: só move o cursor.
    if (static_cast<std::size_t>(tick) < history_.size()) {
        cursor_ = static_cast<std::size_t>(tick);
        return RunSummary{isFinished(), tick, ""};
    }
    // Para a frente: calcula o que falta. Tarefa suspensa não impede, porque o
    // usuário pediu um instante específico; param antes só o fim e a memória.
    cursor_ = history_.size() - 1;
    RunSummary summary = advance(tick, maxBytes, false);
    if (summary.message.empty() && current().tick < tick) {
        summary.message = "A simulação termina no instante " + std::to_string(current().tick) +
                          "; não existe o instante " + std::to_string(tick) + ".";
    }
    return summary;
}

EditResult Simulator::applyEdit(const Edit& edit) {
    const std::size_t k = cursor_;

    // 1. Refaz o instante k até antes do escalonador (D28), a partir de
    //    history[k-1] ou, no instante 0, da configuração carregada.
    SystemSnapshot s = (k == 0) ? baseState(config_) : history_[k - 1];
    if (k > 0) {
        s.occurrences.clear();
        runOneTick(s);
        s.tick = history_[k - 1].tick + 1;
    }
    beginInstant(s);

    // 2. Reaplica as edições anteriores deste instante, na mesma ordem.
    for (const Edit& previous : edits_[k]) applyEditTo(s, previous);

    // 3. Edição nova. Se recusada, history_, edits_ e cursor_ não mudam.
    EditResult result = applyEditTo(s, edit);
    if (!result.ok) return result;

    // 4. A edição pode trazer uma ativação ou um prazo para este instante (novo
    //    ingresso, prazo reduzido); os dois passos são idempotentes. Depois, o
    //    escalonador decide sobre o estado editado (D28).
    releaseActivations(s);
    updateServers(s);
    checkDeadlines(s);
    scheduleAndDispatch(s);

    // 5. O futuro calculado antes deixou de valer (D15).
    std::vector<Edit> done = edits_[k];
    done.push_back(edit);
    history_.resize(k);
    history_.push_back(s);
    edits_.resize(k);
    edits_.push_back(done);
    return result;
}

std::size_t estimateSnapshotBytes(const SystemSnapshot& s) {
    std::size_t bytes = sizeof(SystemSnapshot) + s.algorithm.capacity();
    for (const Task& t : s.tasks) {
        bytes += sizeof(Task) + t.jobs.capacity() * sizeof(Job) + t.id.capacity() +
                 t.color.capacity() + t.rawEvents.capacity() + t.ignoredReason.capacity() +
                 t.blockReason.capacity() + t.sporadicOffsets.capacity() * sizeof(Tick) +
                 t.ssReplenishments.capacity() * sizeof(Replenishment);
    }
    bytes += s.cpus.capacity() * sizeof(CPU) + s.readyQueue.capacity() * sizeof(int) +
             s.aperiodicQueue.capacity() * sizeof(int);
    for (const Occurrence& o : s.occurrences) bytes += sizeof(Occurrence) + o.note.capacity();
    return bytes;
}

RunSummary Simulator::advance(Tick target, std::size_t maxBytes, bool stopWhenStalled) {
    RunSummary summary;
    // Histórico estimado = nº de snapshots x tamanho do snapshot atual (os
    // snapshots de uma simulação têm tamanhos parecidos). O tamanho é
    // recalculado a cada 64 passos para a estimativa não pesar no laço.
    std::size_t perSnapshot = estimateSnapshotBytes(current());
    std::size_t steps = 0;
    while (!isFinished() && current().tick < target) {
        if (stopWhenStalled && stalled(current())) {
            // Lista separada por motivo, para a mensagem dizer o que fazer [A5].
            std::string suspended, waiting;
            for (const Task& t : current().tasks) {
                if (t.ignored || t.state == TaskState::Terminated) continue;
                std::string& list = t.state == TaskState::Suspended ? suspended : waiting;
                list += (list.empty() ? "" : ", ") + t.id;
            }
            summary.message = "Simulação parada no instante " + std::to_string(current().tick) + ": só restam ";
            if (!suspended.empty()) {
                summary.message += "tarefas suspensas (" + suspended + "), que não voltam sozinhas. "
                                   "Retome-as ou force o término delas.";
            }
            if (!waiting.empty()) {
                // Aperiódicas presas a um servidor suspenso e servidores que só
                // esperam aperiódicas suspensas (D48).
                summary.message += std::string(suspended.empty() ? "" : " Restam também ") +
                                   "servidores e aperiódicas/esporádicas (" + waiting +
                                   ") que só voltam a executar quando uma tarefa suspensa for retomada.";
            }
            break;
        }
        if ((history_.size() + 1) * perSnapshot > maxBytes) {
            summary.message = "Simulação interrompida no instante " + std::to_string(current().tick) +
                              ": o histórico de todos os instantes ocuparia mais de " +
                              std::to_string(maxBytes >> 20) + " MB, o máximo de memória reservado para ele. "
                              "Reduza o número de tarefas ou os períodos.";
            break;
        }
        stepForward();
        if (++steps % 64 == 0) perSnapshot = estimateSnapshotBytes(current());
    }
    summary.finished = isFinished();
    summary.ticks = current().tick;
    return summary;
}

RunSummary Simulator::runToEnd(Tick maxTicks, std::size_t maxBytes) {
    RunSummary summary = advance(maxTicks, maxBytes, true);
    if (summary.finished) {
        summary.message = "Simulação concluída no instante " + std::to_string(summary.ticks) + ".";
    } else if (summary.message.empty()) {
        summary.message = "Simulação interrompida no instante " + std::to_string(summary.ticks) +
                          ": limite de " + std::to_string(maxTicks) +
                          " instantes atingido. Use 'avançar' para continuar daqui.";
    }
    return summary;
}
