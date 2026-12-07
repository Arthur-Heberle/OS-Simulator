// =============================================================================
// tests.cpp — Testes automáticos do núcleo da simulação (executável sim_tests).
//
// Verifica o núcleo (simcore) sem janela e sem Qt. Casos descritos em
// docs/testes.md:
//   - contrato do Model.h: cópia por valor, serializeSnapshot, verificador de
//     invariantes, naturalIdLess;
//   - parser: P1–P14 e robustez (§3);
//   - motor: cenários dourados G1–G4, escalonador FIFO (A4.2), invariantes 1–9
//     e fuzz (§2, §4–§6);
//   - histórico e edição: G5, G6, invariante 10, cada tipo de edição, limites
//     de runToEnd/jumpTo, fuzz de edições e tempo do passo com 100 tarefas;
//   - Projeto B: aperiódicas/esporádicas (B1), servidores (B2), teste de
//     escalonabilidade (B3, §7d: testAdmission e testAdmissionEdits) e o estilo
//     de cada célula do Gantt (B4, §7e: ganttCellOf);
//   - revisão final do B (§7f: testReviewFixes): intervalo ativo do SS pelo
//     capítulo, DS no teste do RM (eq. [19]), sorteio só com empate, avisos
//     do BS, seta de chegada do SS e esporádica que viola o tempo mínimo.
// Opções: --rapido reduz o fuzz para 500 sistemas; --grid imprime as grades de
// G1, G2 e G3.
//
// A macro CHECK dispensa biblioteca de testes (design.md §2) e não aborta no
// primeiro erro: conta e mostra todas as falhas. O programa devolve código
// diferente de 0 se alguma falhar.
//
// Requisitos: RG6 (comentários), A4.2 (núcleo separado da interface), B3.
// Decisões: D22 (sim_tests liga só no simcore), D23 (arquivo único de testes),
// D58 (cenários do motor montados sem o teste de escalonabilidade).
//
// Rodar: cmake --build build && build\sim_tests.exe   (Linux: ./build/sim_tests)
// =============================================================================

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "Model.h"
#include "Parser.h"
#include "Scheduler.h"
#include "Simulator.h"

// -----------------------------------------------------------------------------
// Harness mínimo (docs/testes.md §1).
// Contadores globais só deste executável de testes: o núcleo em si não tem
// globais mutáveis (regra do projeto); aqui eles são apenas o placar.
// -----------------------------------------------------------------------------
static int g_checks = 0;  // quantas verificações foram feitas
static int g_fails = 0;   // quantas falharam

// Verifica uma condição; se falsa, imprime arquivo, linha e a expressão que falhou.
#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_fails;                                                           \
            std::cerr << __FILE__ << ":" << __LINE__ << "  CHECK falhou: " #cond \
                      << "\n";                                                   \
        }                                                                        \
    } while (0)

// Igualdade entre dois valores (açúcar sintático para CHECK).
#define CHECK_EQ(a, b) CHECK((a) == (b))

// -----------------------------------------------------------------------------
// Ferramentas de teste (docs/testes.md §1 e §4).
// -----------------------------------------------------------------------------

// Nome legível de cada estado e ocorrência (usado na serialização e nas mensagens).
static const char* stateName(TaskState state) {
    switch (state) {
        case TaskState::NotArrived: return "NotArrived";
        case TaskState::Ready:      return "Ready";
        case TaskState::Running:    return "Running";
        case TaskState::Dormant:    return "Dormant";
        case TaskState::Suspended:  return "Suspended";
        case TaskState::Terminated: return "Terminated";
    }
    return "?";
}

// Nome de cada tipo de ocorrência, para as mensagens de teste e o printGrid.
static const char* occurrenceName(OccurrenceType type) {
    switch (type) {
        case OccurrenceType::Arrival:      return "Arrival";
        case OccurrenceType::Termination:  return "Termination";
        case OccurrenceType::TaskFinished: return "TaskFinished";
        case OccurrenceType::DeadlineMiss: return "DeadlineMiss";
        case OccurrenceType::Dispatch:     return "Dispatch";
        case OccurrenceType::Preemption:   return "Preemption";
        case OccurrenceType::Migration:    return "Migration";
        case OccurrenceType::TieBreakDraw: return "TieBreakDraw";
        case OccurrenceType::CpuOn:        return "CpuOn";
        case OccurrenceType::CpuOff:       return "CpuOff";
        case OccurrenceType::ManualEdit:   return "ManualEdit";
        case OccurrenceType::BudgetExhausted:   return "BudgetExhausted";
        case OccurrenceType::BudgetReplenished: return "BudgetReplenished";
    }
    return "?";
}

// Texto determinístico com TODO o conteúdo de um snapshot (todos os campos de
// tarefas, ocorrências (jobs), CPUs, fila e ocorrências do instante). Dois
// snapshots são iguais se e só se os textos são iguais: é assim que G6 compara
// históricos (retroceder/avançar não muda history[k], invariante 10) e que um
// teste mostra exatamente o que divergiu. Como o modelo não tem ponteiros
// (D21), o texto depende só dos valores.
static std::string serializeSnapshot(const SystemSnapshot& s) {
    std::ostringstream out;
    out << "tick=" << s.tick << " algorithm=" << s.algorithm << " quantum=" << s.quantum
        << " seed=" << s.seed << "\n";
    for (std::size_t i = 0; i < s.tasks.size(); ++i) {
        const Task& t = s.tasks[i];
        out << "task[" << i << "] id=" << t.id << " color=" << t.color << " arrival=" << t.arrival
            << " duration=" << t.duration << " period=" << t.period << " deadline=" << t.deadline
            << " kind=" << static_cast<int>(t.kind) << " server=" << static_cast<int>(t.server)
            << " ignored=" << t.ignored << " ignoredReason=" << t.ignoredReason
            << " rawEvents=" << t.rawEvents << " state=" << stateName(t.state) << " cpu=" << t.cpu
            << " lastCpu=" << t.lastCpu << " nextRelease=" << t.nextRelease
            << " released=" << t.released << " completed=" << t.completed
            << " runTicks=" << t.runTicks << " waitTicks=" << t.waitTicks
            << " firstStart=" << t.firstStart << " finishTime=" << t.finishTime
            << " preemptions=" << t.preemptions << " migrations=" << t.migrations
            << " deadlineMisses=" << t.deadlineMisses << " basePriority=" << t.basePriority
            << " effPriority=" << t.effPriority << " blockReason=" << t.blockReason
            << " serverBudget=" << t.serverBudget << " servedBy=" << t.servedBy
            << " ssIntervalStart=" << t.ssIntervalStart << " ssConsumed=" << t.ssConsumed << " ssReplenishments=";
        for (const Replenishment& r : t.ssReplenishments) out << "(" << r.at << "," << r.amount << ")";
        out << " sporadicOffsets=";
        for (Tick offset : t.sporadicOffsets) out << offset << ",";
        out << " jobs=";
        for (const Job& j : t.jobs) {
            out << "(" << j.release << "," << j.absDeadline << "," << j.duration << ","
                << j.remaining << "," << j.missed << ")";
        }
        out << "\n";
    }
    for (std::size_t c = 0; c < s.cpus.size(); ++c) {
        const CPU& cpu = s.cpus[c];
        out << "cpu[" << c << "] id=" << cpu.id << " task=" << cpu.taskIndex << " on=" << cpu.on
            << " quantumUsed=" << cpu.quantumUsed << " busy=" << cpu.ticksBusy
            << " off=" << cpu.ticksOff << "\n";
    }
    out << "ready=";
    for (int index : s.readyQueue) out << index << ",";
    out << " aperiodicQueue=";
    for (int index : s.aperiodicQueue) out << index << ",";
    out << "\n";
    for (const Occurrence& o : s.occurrences) {
        out << "occ " << occurrenceName(o.type) << " task=" << o.taskIndex << " cpu=" << o.cpuIndex
            << " note=" << o.note << "\n";
    }
    return out.str();
}

// Id da tarefa que ocupa a CPU 'cpu' em [tick, tick+1), ou "-" se a CPU está
// sem tarefa (D3: a coluna 'tick' do Gantt é lida de history[tick]).
static std::string taskOn(const std::vector<SystemSnapshot>& history, Tick tick, int cpu) {
    const SystemSnapshot& s = history[static_cast<std::size_t>(tick)];
    int index = s.cpus[static_cast<std::size_t>(cpu)].taskIndex;
    return index < 0 ? "-" : s.tasks[static_cast<std::size_t>(index)].id;
}

// Quantas ocorrências do tipo 'type' a tarefa 'taskIndex' teve no histórico
// inteiro (-1 = qualquer tarefa).
static int countOcc(const std::vector<SystemSnapshot>& history, OccurrenceType type, int taskIndex) {
    int count = 0;
    for (const SystemSnapshot& s : history) {
        for (const Occurrence& o : s.occurrences) {
            if (o.type == type && (taskIndex < 0 || o.taskIndex == taskIndex)) ++count;
        }
    }
    return count;
}

// Instantes em que a ocorrência 'type' aconteceu para a tarefa 'taskIndex'
// (-1 = qualquer), em ordem: compara direto com as listas de docs/testes.md.
static std::vector<Tick> occTicks(const std::vector<SystemSnapshot>& history, OccurrenceType type,
                                  int taskIndex) {
    std::vector<Tick> ticks;
    for (const SystemSnapshot& s : history) {
        for (const Occurrence& o : s.occurrences) {
            if (o.type == type && (taskIndex < 0 || o.taskIndex == taskIndex)) {
                ticks.push_back(s.tick);
            }
        }
    }
    return ticks;
}

// Verifica as invariantes de docs/testes.md §4 que valem para QUALQUER
// histórico (feito à mão ou pelo motor): 1, 2, 3, 4, 5, 7 e 8. Devolve a
// lista de violações, cada uma com o instante e o número da invariante;
// vazia = tudo certo. Ficam para as fases do motor: 6 (estado final após 10
// ocorrências), 9 (determinismo entre duas execuções) e 10 (ida e volta).
static std::vector<std::string> checkInvariants(const std::vector<SystemSnapshot>& history) {
    std::vector<std::string> errors;
    auto fail = [&errors](Tick tick, int number, const std::string& what) {
        errors.push_back("instante " + std::to_string(tick) + ", invariante " +
                         std::to_string(number) + ": " + what);
    };

    for (std::size_t k = 0; k < history.size(); ++k) {
        const SystemSnapshot& s = history[k];
        const int cpuCount = static_cast<int>(s.cpus.size());
        const int taskCount = static_cast<int>(s.tasks.size());

        // 5. O relógio anda de 1 em 1: history[k].tick == k.
        if (s.tick != static_cast<Tick>(k)) {
            fail(s.tick, 5, "history[" + std::to_string(k) + "].tick errado");
        }

        // 1. Espelho tarefa <-> CPU: Running está em exatamente uma CPU e a CPU aponta para ela.
        // Etapa B2 (D39): o servidor não ocupa CPU (cpu = -1); Running quer dizer
        // que pelo menos uma CPU executa uma aperiódica presa a ele.
        for (int i = 0; i < taskCount; ++i) {
            const Task& t = s.tasks[i];
            if (isServer(t)) {
                int cpusOfServer = 0;
                for (const CPU& cpu : s.cpus) {
                    if (cpu.taskIndex >= 0 && cpu.taskIndex < taskCount && s.tasks[cpu.taskIndex].servedBy == i) ++cpusOfServer;
                }
                if (t.cpu != -1) fail(s.tick, 1, "servidor " + t.id + " com cpu própria");
                if ((t.state == TaskState::Running) != (cpusOfServer > 0)) {
                    fail(s.tick, 1, "servidor " + t.id + ": estado Running incoerente com as CPUs que atende");
                }
                // 14. Capacidade global (R7, R8): num tick, no máximo tantas CPUs
                // quanto a capacidade restante (cada uma consome 1).
                if (usesBudget(t) && cpusOfServer > t.serverBudget) {
                    fail(s.tick, 14, "servidor " + t.id + " em mais CPUs que a capacidade restante");
                }
                // 13. Capacidade nunca negativa nem acima de C_s (duração).
                if (usesBudget(t) && (t.serverBudget < 0 || t.serverBudget > t.duration)) {
                    fail(s.tick, 13, "servidor " + t.id + " com capacidade fora de [0, C]");
                }
                continue;
            }
            if (t.state == TaskState::Running) {
                if (t.cpu < 0 || t.cpu >= cpuCount || s.cpus[t.cpu].taskIndex != i) {
                    fail(s.tick, 1, "tarefa " + t.id + " Running sem CPU coerente");
                }
            } else if (t.cpu != -1) {
                fail(s.tick, 1, "tarefa " + t.id + " fora de Running mas com cpu = " + std::to_string(t.cpu));
            }
        }
        bool someCpuOff = false;
        for (int c = 0; c < cpuCount; ++c) {
            const CPU& cpu = s.cpus[c];
            if (cpu.taskIndex != -1) {
                if (cpu.taskIndex < 0 || cpu.taskIndex >= taskCount ||
                    s.tasks[cpu.taskIndex].state != TaskState::Running ||
                    s.tasks[cpu.taskIndex].cpu != c) {
                    fail(s.tick, 1, "CPU " + std::to_string(c) + " aponta para tarefa incoerente");
                }
            }
            // 2. CPU desligada <=> sem tarefa (A1.2).
            if (cpu.on != (cpu.taskIndex != -1)) {
                fail(s.tick, 2, "CPU " + std::to_string(c) + " com 'on' incoerente com a tarefa");
            }
            if (!cpu.on) someCpuOff = true;
            // 7. Todo tick já executado foi contado como ocupado ou desligado.
            if (cpu.ticksBusy + cpu.ticksOff != s.tick) {
                fail(s.tick, 7, "CPU " + std::to_string(c) + ": busy + off != tick");
            }
        }
        // 2. Conservação de trabalho: nenhuma tarefa pronta com CPU desligada.
        // A que espera na fila de aperiódicas (com servidor) não conta: só os
        // servidores a atendem [B1.1], e um servidor sem capacidade a deixa
        // esperar. Servidor pronto (tem trabalho e capacidade), inclusive o
        // BS, nunca fica sem CPU com CPU desligada (D40, D42).
        const bool serverPresent = hasServer(s.tasks);
        for (int i = 0; i < taskCount; ++i) {
            const bool readyServer = isServer(s.tasks[i]) && s.tasks[i].state == TaskState::Ready;
            if (someCpuOff && s.tasks[i].state == TaskState::Ready &&
                (readyServer || isCandidate(s.tasks[i], serverPresent))) {
                fail(s.tick, 2, "tarefa " + s.tasks[i].id + " Ready com CPU desligada");
            }
        }
        // 14. Uma aperiódica (como toda tarefa) nunca está em duas CPUs.
        for (int c = 0; c < cpuCount; ++c) {
            for (int d = c + 1; d < cpuCount; ++d) {
                if (s.cpus[c].taskIndex >= 0 && s.cpus[c].taskIndex == s.cpus[d].taskIndex) {
                    fail(s.tick, 14, "tarefa em duas CPUs");
                }
            }
        }

        // 11. Filas (Etapa B1, D34/D35): toda tarefa Ready está em exatamente
        // uma fila; a de aperiódicas só existe com servidor e só tem
        // aperiódicas/esporádicas; a de prontos nunca tem quem usa a de aperiódicas.
        std::vector<int> inQueues(static_cast<std::size_t>(taskCount), 0);
        for (int index : s.readyQueue) {
            if (index < 0 || index >= taskCount) { fail(s.tick, 11, "índice inválido na fila de prontos"); continue; }
            ++inQueues[index];
            if (usesAperiodicQueue(s.tasks[index], serverPresent)) {
                fail(s.tick, 11, "aperiódica " + s.tasks[index].id + " na fila de prontos com servidor no sistema");
            }
        }
        for (int index : s.aperiodicQueue) {
            if (index < 0 || index >= taskCount) { fail(s.tick, 11, "índice inválido na fila de aperiódicas"); continue; }
            ++inQueues[index];
            if (!usesAperiodicQueue(s.tasks[index], serverPresent) || s.tasks[index].servedBy != -1) {
                fail(s.tick, 11, "tarefa " + s.tasks[index].id + " na fila de aperiódicas sem dever estar");
            }
        }
        for (int i = 0; i < taskCount; ++i) {
            // A presa a um servidor não está em fila global (B2.2): só ele a atende.
            const bool held = s.tasks[i].servedBy >= 0 && usesAperiodicQueue(s.tasks[i], serverPresent);
            const int expected = s.tasks[i].state == TaskState::Ready && !held ? 1 : 0;
            if (inQueues[i] != expected) fail(s.tick, 11, "tarefa " + s.tasks[i].id + " fora da fila certa");
        }
        // 12. Não interferência [B1.1, B2.2]: com servidor, a aperiódica/
        // esporádica só executa dentro de um servidor vivo, que a prendeu (R5).
        for (int i = 0; i < taskCount; ++i) {
            const Task& t = s.tasks[i];
            if (usesAperiodicQueue(t, serverPresent) && t.state == TaskState::Running &&
                (t.servedBy < 0 || t.servedBy >= taskCount || s.tasks[t.servedBy].state != TaskState::Running)) {
                fail(s.tick, 12, "aperiódica " + t.id + " executando fora de servidor");
            }
            if (t.servedBy >= 0 && (t.servedBy >= taskCount || !isServer(s.tasks[t.servedBy]) || !isAperiodicKind(t) ||
                                    t.state == TaskState::Terminated ||
                                    s.tasks[t.servedBy].state == TaskState::Terminated)) {
                fail(s.tick, 12, "tarefa " + t.id + " presa a servidor inválido");
            }
        }

        // 3. Tempo restante nunca negativo, e só quem estava Running consumiu tempo
        // (o servidor conta os ticks em que executou alguma aperiódica, D39).
        for (int i = 0; i < taskCount; ++i) {
            const Task& t = s.tasks[i];
            for (const Job& j : t.jobs) {
                if (j.remaining < 0 || j.remaining > j.duration) {
                    fail(s.tick, 3, "tarefa " + t.id + " com remaining fora de [0, duração]");
                }
            }
            if (k > 0 && i < static_cast<int>(history[k - 1].tasks.size())) {
                const Task& before = history[k - 1].tasks[i];
                Tick expected = before.runTicks + (before.state == TaskState::Running ? 1 : 0);
                if (t.runTicks != expected) {
                    fail(s.tick, 3, "tarefa " + t.id + " consumiu tempo sem estar Running");
                }
            }
        }

        // 4. Prioridade: nenhuma Ready está num grupo de prioridade ANTES de uma
        // Running (o escalonador ordena; quem executa são os primeiros grupos).
        if (SchedulerFn scheduler = findScheduler(s.algorithm)) {
            PriorityGroups groups = scheduler(s);
            std::vector<int> groupOf(static_cast<std::size_t>(taskCount), -1);
            for (std::size_t g = 0; g < groups.size(); ++g) {
                for (int index : groups[g]) groupOf[static_cast<std::size_t>(index)] = static_cast<int>(g);
            }
            for (int r = 0; r < taskCount; ++r) {
                if (s.tasks[r].state != TaskState::Ready || groupOf[r] < 0) continue;
                for (int u = 0; u < taskCount; ++u) {
                    if (s.tasks[u].state == TaskState::Running && groupOf[u] > groupOf[r]) {
                        fail(s.tick, 4, "Ready " + s.tasks[r].id + " mais prioritária que Running " + s.tasks[u].id);
                    }
                }
            }
        }
    }

    // 8. Cada perda de prazo contada no TCB tem exatamente uma ocorrência DeadlineMiss.
    if (!history.empty()) {
        const SystemSnapshot& last = history.back();
        for (int i = 0; i < static_cast<int>(last.tasks.size()); ++i) {
            if (countOcc(history, OccurrenceType::DeadlineMiss, i) != last.tasks[i].deadlineMisses) {
                fail(last.tick, 8, "tarefa " + last.tasks[i].id + ": deadlineMisses != nº de DeadlineMiss");
            }
        }
    }
    return errors;
}

// Imprime as violações (se houver), para o teste que falhou mostrar o motivo.
static bool noViolations(const std::vector<std::string>& violations) {
    for (const std::string& v : violations) std::cerr << "  " << v << "\n";
    return violations.empty();
}

// -----------------------------------------------------------------------------
// Teste de fumaça: o núcleo compila, liga e um SystemSnapshot copiado por
// valor é independente do original, propriedade de que o histórico depende
// (D16, D21).
// -----------------------------------------------------------------------------
static void testBuildSmoke() {
    // CPU começa sem tarefa (taskIndex = -1), como definido em Model.h (A1.2).
    CPU cpu;
    CHECK_EQ(cpu.taskIndex, -1);
    CHECK_EQ(cpu.ticksOff, 0);

    // Snapshot com uma tarefa e duas CPUs; a cópia não pode compartilhar dados.
    SystemSnapshot original;
    original.tasks.push_back(Task());
    original.cpus.resize(2);
    SystemSnapshot copy = original;
    copy.cpus[0].taskIndex = 0;
    copy.tick = 1;
    CHECK_EQ(copy.tasks.size(), 1u);
    CHECK_EQ(original.cpus[0].taskIndex, -1);  // o original não mudou
    CHECK_EQ(original.tick, 0);

    // Ligação com simcore: parser, registro de escalonadores e Simulator
    // funcionam juntos (os testes completos vêm nas Fases 2 a 4).
    ParseResult parsed = parser::parseConfig("EDF;2;2\n1;FF0000;0;1;4;4\n");
    CHECK(parsed.errors.empty());
    CHECK(findScheduler("edf") != nullptr);  // sem diferenciar caixa (A3.3.2)
    Simulator simulator;
    CHECK(simulator.load(parsed.config));
    CHECK_EQ(simulator.current().cpus.size(), 2u);
    CHECK_EQ(simulator.cursor(), 0u);
}

// -----------------------------------------------------------------------------
// Contrato do Model.h
// -----------------------------------------------------------------------------

// serializeSnapshot: cópia => mesmo texto; qualquer campo diferente => texto diferente.
static void testSerializeSnapshot() {
    SystemSnapshot a;
    a.tasks.push_back(Task());
    a.tasks[0].id = "T1";
    a.tasks[0].jobs.push_back(Job{0, 4, 1, 1, false});
    a.cpus.resize(1);
    a.occurrences.push_back(Occurrence{OccurrenceType::Arrival, 0, -1, ""});
    SystemSnapshot b = a;
    CHECK_EQ(serializeSnapshot(a), serializeSnapshot(b));
    b.tasks[0].jobs[0].remaining = 0;       // campo de um Job
    CHECK(serializeSnapshot(a) != serializeSnapshot(b));
    b = a;
    b.cpus[0].ticksOff = 1;                 // campo de uma CPU
    CHECK(serializeSnapshot(a) != serializeSnapshot(b));
    b = a;
    b.occurrences[0].note = "enfileirada";  // ocorrência do instante
    CHECK(serializeSnapshot(a) != serializeSnapshot(b));
    b = a;
    b.tasks[0].sporadicOffsets.push_back(5);  // instantes da esporádica (B1.3)
    CHECK(serializeSnapshot(a) != serializeSnapshot(b));
    b = a;
    b.aperiodicQueue.push_back(0);            // fila de aperiódicas (B1.1)
    CHECK(serializeSnapshot(a) != serializeSnapshot(b));
}

// ParseResult::ok() e valores padrão do Edit (nenhum campo sem inicializar).
static void testModelDefaults() {
    ParseResult result;
    CHECK(result.ok());
    result.warnings.push_back("aviso");
    CHECK(result.ok());                     // aviso não impede carregar [A3.3.7]
    result.errors.push_back("erro");
    CHECK(!result.ok());

    Edit edit;
    CHECK_EQ(edit.taskIndex, -1);
    CHECK_EQ(edit.value, 0);
    EditResult editResult;
    CHECK(!editResult.ok);
}

// naturalIdLess: ordem natural por blocos [A2.5] (D4), e é um critério de
// ordenação válido (irreflexivo, assimétrico e transitivo).
static void testNaturalIdLess() {
    // O trio que quebra a regra "numérico se ambos forem números, senão texto".
    CHECK(naturalIdLess("2", "10"));
    CHECK(naturalIdLess("1A", "2"));
    CHECK(naturalIdLess("1A", "10"));
    CHECK(!naturalIdLess("10", "1A"));
    CHECK(naturalIdLess("T2", "T10"));
    CHECK(naturalIdLess("BS01", "BS2"));
    CHECK(naturalIdLess("a", "B"));         // texto sem diferenciar maiúsculas
    CHECK(!naturalIdLess("7", "7"));

    std::vector<std::string> ids = {"10", "2", "1A", "T10", "T2", "BS2", "BS01",
                                    "b", "A", "01", "1", "a2", "PS1"};
    int bad = 0;
    for (const std::string& x : ids) {
        if (naturalIdLess(x, x)) ++bad;                                  // irreflexiva
        for (const std::string& y : ids) {
            if (naturalIdLess(x, y) && naturalIdLess(y, x)) ++bad;       // assimétrica
            for (const std::string& z : ids) {
                if (naturalIdLess(x, y) && naturalIdLess(y, z) && !naturalIdLess(x, z)) ++bad;  // transitiva
            }
        }
    }
    CHECK_EQ(bad, 0);

    std::sort(ids.begin(), ids.end(), naturalIdLess);
    std::vector<std::string> expected = {"01", "1", "1A", "2", "10", "A", "a2", "b",
                                         "BS01", "BS2", "PS1", "T2", "T10"};
    CHECK(ids == expected);
}

// O verificador de invariantes acusa estados impossíveis (senão um histórico
// errado passaria em silêncio nas próximas fases).
static void testInvariantChecker() {
    SystemSnapshot s;
    s.tasks.push_back(Task());
    s.tasks[0].id = "T1";
    s.tasks[0].state = TaskState::Ready;
    s.tasks[0].jobs.push_back(Job{0, 4, 1, 1, false});
    s.cpus.resize(1);
    s.cpus[0].on = false;                   // CPU desligada com tarefa pronta: viola a invariante 2
    CHECK(!checkInvariants({s}).empty());

    s.cpus[0].on = true;
    s.cpus[0].taskIndex = 0;                // CPU aponta para tarefa que não está Running: viola a 1
    CHECK(!checkInvariants({s}).empty());

    s.tasks[0].state = TaskState::Running;
    s.tasks[0].cpu = 0;                     // agora coerente
    CHECK(noViolations(checkInvariants({s})));

    s.tick = 3;                             // history[0] com tick 3: viola a 5 (e a 7)
    CHECK(!checkInvariants({s}).empty());

    // Etapa B1: pronta fora de qualquer fila viola a 11; com servidor, a
    // aperiódica na fila de prontos viola a 11 e executando viola a 12.
    SystemSnapshot q;
    q.tasks.resize(2);
    q.tasks[0].id = "BS1";
    q.tasks[0].server = ServerType::BS;
    q.tasks[1].id = "A";
    q.tasks[1].kind = TaskKind::Aperiodic;
    q.tasks[1].state = TaskState::Ready;
    q.tasks[1].jobs.push_back(Job{0, NO_DEADLINE, 1, 1, false});
    q.cpus.resize(1);
    q.cpus[0].on = false;
    CHECK(!checkInvariants({q}).empty());   // A pronta e em nenhuma fila
    q.readyQueue = {1};
    CHECK(!checkInvariants({q}).empty());   // fila errada: há servidor
    q.readyQueue.clear();
    q.aperiodicQueue = {1};
    CHECK(noViolations(checkInvariants({q})));  // esperar na fila de aperiódicas com CPU desligada é válido
    q.aperiodicQueue.clear();
    q.tasks[1].state = TaskState::Running;
    q.tasks[1].cpu = 0;
    q.cpus[0].taskIndex = 1;
    q.cpus[0].on = true;
    CHECK(!checkInvariants({q}).empty());   // 12: aperiódica executando fora de servidor
}


// -----------------------------------------------------------------------------
// Parser (docs/testes.md §3: P1–P14 e robustez)
// -----------------------------------------------------------------------------

// Chama o parser e conta como falha se alguma exceção escapar (design.md §8).
static ParseResult parse(const std::string& text) {
    try {
        return parser::parseConfig(text);
    } catch (...) {
        ++g_checks;
        ++g_fails;
        std::cerr << "  exceção escapou do parser\n";
        return ParseResult();
    }
}

// Alguma mensagem contém TODOS os trechos pedidos? (as mensagens precisam
// trazer linha, campo, valor e motivo, A3.3.6)
static bool hasMessage(const std::vector<std::string>& messages, const std::vector<std::string>& parts) {
    for (const std::string& message : messages) {
        bool all = true;
        for (const std::string& part : parts) {
            if (message.find(part) == std::string::npos) all = false;
        }
        if (all) return true;
    }
    return false;
}

// Arquivo do P1; os casos P2–P4 e P6 são variações dele e devem dar o mesmo resultado.
static const std::string P1_TEXT =
    "RM;2;2\n"
    "1;ff0000;0;1;4;4\n"
    "2;00FF00;0;2;6;6\n"
    "3;0000ff;1;1;8;8\n";

// "Mesmo resultado" = mesma Config (comparada pelo texto de serializeConfig,
// que tem todos os campos do arquivo) e mesmas mensagens.
static bool sameResult(const ParseResult& a, const ParseResult& b) {
    return parser::serializeConfig(a.config) == parser::serializeConfig(b.config) &&
           a.errors == b.errors && a.warnings == b.warnings;
}

// P1–P4, P6: caso básico e variações de formatação que não podem mudar o
// resultado (A3.3.2, A3.3.3, A3.3.6, A3.3.7).
static void testParserFormatting() {
    const ParseResult p1 = parse(P1_TEXT);
    CHECK(p1.ok());
    CHECK(p1.warnings.empty());
    CHECK_EQ(p1.config.algorithm, std::string("RM"));
    CHECK_EQ(p1.config.quantum, 2);
    CHECK_EQ(p1.config.cpuCount, 2);
    CHECK_EQ(p1.config.tasks.size(), 3u);
    CHECK_EQ(p1.config.tasks[0].color, std::string("FF0000"));  // normalizada em maiúsculas
    CHECK_EQ(p1.config.tasks[2].color, std::string("0000FF"));
    CHECK_EQ(p1.config.tasks[1].duration, 2);
    CHECK_EQ(p1.config.tasks[1].period, 6);
    CHECK_EQ(p1.config.tasks[2].arrival, 1);
    CHECK_EQ(p1.config.tasks[2].deadline, 8);
    CHECK(!p1.config.tasks[0].ignored);

    // P2: fim de linha do Windows (\r\n) e também CR isolado.
    std::string crlf, cr;
    for (char c : P1_TEXT) {
        crlf += (c == '\n') ? std::string("\r\n") : std::string(1, c);
        cr += (c == '\n') ? '\r' : c;
    }
    CHECK(sameResult(parse(crlf), p1));
    CHECK(sameResult(parse(cr), p1));

    // P3: BOM UTF-8 no início (o Bloco de Notas grava assim).
    CHECK(sameResult(parse("\xEF\xBB\xBF" + P1_TEXT), p1));
    const ParseResult bomEdf = parse("\xEF\xBB\xBF" "EDF;2;1\n1;FF0000;0;1;4;4\n");
    CHECK(bomEdf.ok());
    CHECK_EQ(bomEdf.config.algorithm, std::string("EDF"));  // o BOM não "gruda" no algoritmo

    // P4: ';' final em algumas linhas (inclusive a do sistema) e em outras não.
    CHECK(sameResult(parse("RM;2;2;\n1;ff0000;0;1;4;4;\n2;00FF00;0;2;6;6\n3;0000ff;1;1;8;8;\n"), p1));

    // P6: linhas em branco, linhas só com espaços/tabs e espaços em volta dos campos.
    CHECK(sameResult(parse("\n   \n RM ; 2 ;2\n\t\n1 ; ff0000;0; 1 ;4;4\n\n2;00FF00 ;0;2;6;6  \n 3;0000ff;1;1;8;8\n   "), p1));

    // Sinal '+' é aceito (na dúvida, aceitar: A3.3.7).
    CHECK(sameResult(parse("RM;+2;2\n1;ff0000;+0;1;4;4\n2;00FF00;0;2;+6;6\n3;0000ff;1;1;8;+8\n"), p1));
}

// P5, P7–P10: linha do sistema, mínimo de linhas e ids.
static void testParserSystemAndIds() {
    // P5: maiúsculas e minúsculas tratadas como iguais [A3.3.2].
    const ParseResult rm = parse("rM;2;1\n1;f0e0d0;0;1;4;4\n");
    CHECK(rm.ok());
    CHECK_EQ(rm.config.algorithm, std::string("RM"));
    CHECK_EQ(rm.config.tasks[0].color, std::string("F0E0D0"));
    const ParseResult edf = parse("edf;1;1\n1;FF0000;0;1;4;4\n");
    CHECK_EQ(edf.config.algorithm, std::string("EDF"));
    CHECK_EQ(edf.config.quantum, 1);

    // Linha do sistema com campos vazios: padrões com aviso [A3.2].
    const ParseResult defaults = parse(";;\n1;FF0000;0;1;4;4\n");
    CHECK(defaults.ok());
    CHECK_EQ(defaults.config.algorithm, std::string("RM"));
    CHECK_EQ(defaults.config.quantum, 2);
    CHECK_EQ(defaults.config.cpuCount, 1);
    CHECK_EQ(defaults.warnings.size(), 3u);

    // P7: só a linha do sistema (linhas em branco não contam).
    const ParseResult onlySystem = parse("RM;2;1\n\n   \n");
    CHECK(!onlySystem.ok());
    CHECK(hasMessage(onlySystem.errors, {"ao menos 2 linhas"}));

    // P8: algoritmo desconhecido: erro com a linha e a lista do registro.
    const ParseResult unknown = parse("XYZ;2;1\n1;FF0000;0;1;4;4\n");
    CHECK(!unknown.ok());
    CHECK(hasMessage(unknown.errors, {"Linha 1", "XYZ", "EDF, RM"}));

    // P9: qtde_cpus fora de 1..MAX_CPUS ou não inteiro [RG2] (D12).
    for (const std::string bad : {"0", "65", "abc", "1.5", "-1"}) {
        const ParseResult r = parse("RM;2;" + bad + "\n1;FF0000;0;1;4;4\n");
        CHECK(!r.ok());
        CHECK(hasMessage(r.errors, {"Linha 1", "qtde_cpus", "'" + bad + "'", "entre 1 e 64"}));
    }
    CHECK_EQ(parse("RM;2;1\n1;FF0000;0;1;4;4\n").config.cpuCount, 1);
    CHECK_EQ(parse("RM;2;64\n1;FF0000;0;1;4;4\n").config.cpuCount, MAX_CPUS);
    // Quantum 0 carrega (RM e EDF não usam quantum, Q4; A3.3.7); negativo é erro.
    const ParseResult zeroQuantum = parse("RM;0;1\n1;FF0000;0;1;4;4\n");
    CHECK(zeroQuantum.ok());
    CHECK_EQ(zeroQuantum.config.quantum, 0);
    CHECK(hasMessage(parse("RM;-1;1\n1;FF0000;0;1;4;4\n").errors, {"quantum", "entre 0 e"}));

    // P10: id duplicado, sem diferenciar maiúsculas, citando as duas linhas.
    const ParseResult dup = parse("RM;2;1\na1;FF0000;0;1;4;4\nX;00FF00;0;1;4;4\nA1;0000FF;0;1;4;4\n");
    CHECK(!dup.ok());
    CHECK(hasMessage(dup.errors, {"Linha 4", "'A1'", "linha 2"}));
    CHECK(!parse("RM;2;1\n;FF0000;0;1;4;4\n").ok());  // id vazio
}

// P11: cores (D17, A2.1).
static void testParserColors() {
    for (const std::string bad : {"GG0000", "FFF", "1234567"}) {
        const ParseResult r = parse("RM;2;1\n1;" + bad + ";0;1;4;4\n");
        CHECK(!r.ok());
        CHECK(hasMessage(r.errors, {"Linha 2", "'" + bad + "'", "RRGGBB"}));
    }
    const ParseResult hash = parse("RM;2;1\n1;#ff0000;0;1;4;4\n");
    CHECK(hash.ok());
    CHECK_EQ(hash.config.tasks[0].color, std::string("FF0000"));

    // Vazia: paleta automática, sem erro; repetida ou preta: aviso e outra cor livre.
    const ParseResult r = parse("RM;2;1\n1;FF0000;0;1;4;4\n2;;0;1;4;4\n3;ff0000;0;1;4;4\n4;000000;0;1;4;4\n");
    CHECK(r.ok());
    CHECK(hasMessage(r.warnings, {"Linha 3", "não tem cor"}));
    CHECK(hasMessage(r.warnings, {"Linha 4", "FF0000", "já é usada na linha 2"}));
    CHECK(hasMessage(r.warnings, {"Linha 5", "000000", "escura"}));
    std::vector<std::string> colors;
    for (const Task& t : r.config.tasks) colors.push_back(t.color);
    std::sort(colors.begin(), colors.end());
    CHECK(std::adjacent_find(colors.begin(), colors.end()) == colors.end());  // todas diferentes
    CHECK(r.config.tasks[3].color != "000000");

    // Quase branca vinda do arquivo: aviso e outra cor (pareceria "pronta", A2.1).
    const ParseResult white = parse("RM;2;1\n1;FFFFFF;0;1;4;4\n2;f0f0f0;0;1;4;4\n");
    CHECK(white.ok());
    CHECK(hasMessage(white.warnings, {"Linha 2", "FFFFFF", "clara demais"}));
    CHECK(hasMessage(white.warnings, {"Linha 3", "F0F0F0", "clara demais"}));
    CHECK(white.config.tasks[0].color != "FFFFFF");

    // A paleta automática nunca escolhe preto nem branco, mesmo com muitas tarefas.
    std::string many = "RM;2;1\n";
    for (int i = 0; i < 300; ++i) many += "T" + std::to_string(i) + ";;0;1;5\n";
    bool extremes = false;
    for (const Task& t : parse(many).config.tasks) {
        unsigned v = static_cast<unsigned>(std::stoul(t.color, nullptr, 16));
        unsigned red = (v >> 16) & 0xFF, green = (v >> 8) & 0xFF, blue = v & 0xFF;
        if ((red < 0x40 && green < 0x40 && blue < 0x40) || (red > 0xE0 && green > 0xE0 && blue > 0xE0)) extremes = true;
    }
    CHECK(!extremes);
}

// P12: número inválido em cada campo: erro com linha, campo e valor.
static void testParserNumbers() {
    struct Case { std::string line; std::string field; std::string value; };
    const std::vector<Case> cases = {
        {"1;FF0000;-1;1;4;4", "ingresso", "-1"},
        {"1;FF0000;0;0;4;4", "duracao", "0"},
        {"1;FF0000;0;1;x;4", "periodo", "x"},
        {"1;FF0000;0;1;4;-2", "prazo", "-2"},
        {"1;FF0000;0;1.5;4;4", "duracao", "1.5"},
        {"1;FF0000;0;1;4;4;", "", ""},  // controle: válido
        {"1;FF0000;0;1;1000000001;4", "periodo", "1000000001"},
        {"1;FF0000;0;1;-1000000001;4", "periodo", "-1000000001"},  // faixa simétrica no B
        {"1;FF0000;0;1", "periodo", ""},  // obrigatório ausente
    };
    for (const Case& c : cases) {
        const ParseResult r = parse("RM;2;1\n" + c.line + "\n");
        if (c.field.empty()) {
            CHECK(r.ok());
        } else {
            CHECK(!r.ok());
            CHECK(hasMessage(r.errors, {"Linha 2", "'" + c.field + "'", c.value}));
        }
    }
    // periodo < 0: era erro no Projeto A (Q10: "no A é erro, no B tem suas
    // particularidades"); no B indica tarefa esporádica [B1.3]. Sem instantes
    // em lista_eventos ela nunca seria ativada: carrega, ignorada, com aviso (D31).
    const ParseResult negative = parse("RM;2;1\n1;FF0000;0;1;-5;4\n");
    CHECK(negative.ok());
    CHECK(negative.config.tasks.size() == 1 && negative.config.tasks[0].kind == TaskKind::Sporadic);
    CHECK(negative.config.tasks.size() == 1 && negative.config.tasks[0].ignored);
    CHECK(hasMessage(negative.warnings, {"Linha 2", "'1'", "esporádica", "lista_eventos"}));
    CHECK(hasMessage(negative.warnings, {"Nenhuma tarefa para simular"}));
    // Vários erros na mesma linha aparecem todos de uma vez.
    CHECK_EQ(parse("RM;2;1\n1;FF0000;-1;0;x;-2\n").errors.size(), 4u);
}

// P13 (revisto no B1 e no B2): a aperiódica deixa de ser ignorada [B1.2].
// BS01 com período > 0 é reconhecido como servidor (D37) e o aviso diz que,
// como no capítulo, duração e período do BS não limitam nada (R3); com
// servidor no arquivo, a aperiódica espera na fila de aperiódicas (D34).
// PS/DS/SS: o aviso mostra a capacidade (duracao) e o período lidos [B2.1].
static void testParserScope() {
    const ParseResult r = parse("RM;2;1\n1;FF0000;0;1;4;4\n2;00FF00;0;1;0;4\nBS01;0000FF;0;1;5;5\n");
    CHECK(r.ok());
    CHECK_EQ(r.config.tasks.size(), 3u);
    const Task& aperiodic = r.config.tasks[1];
    CHECK(!aperiodic.ignored);
    CHECK(aperiodic.kind == TaskKind::Aperiodic);
    CHECK_EQ(aperiodic.period, 0);    // o período 0 fica guardado no TCB [B1.2]
    CHECK_EQ(aperiodic.deadline, 4);  // prazo informado: vale a partir do ingresso
    CHECK(!hasMessage(r.warnings, {"Linha 3"}));
    const Task& server = r.config.tasks[2];
    CHECK(!server.ignored);
    CHECK(server.kind == TaskKind::Periodic);
    CHECK(server.server == ServerType::BS);
    CHECK(hasMessage(r.warnings, {"Linha 4", "'BS01'", "Background Server", "não limitam nada"}));
    const ParseResult ps = parse("RM;2;1\nPS01;FF0000;0;2;10\n");
    CHECK(ps.config.tasks[0].server == ServerType::PS);
    CHECK(hasMessage(ps.warnings, {"Linha 2", "'PS01'", "Polling Server", "capacidade 2", "período 10"}));
    CHECK(hasMessage(r.warnings, {"1 tarefa(s) aperiódica(s)/esporádica(s)", "(BS01)", "fila de aperiódicas"}));

    // Prefixo de servidor: BS/PS/DS/SS + número, sem diferenciar maiúsculas [B2, A3.3.2].
    CHECK(serverTypeFromId("ps2") == ServerType::PS);
    CHECK(serverTypeFromId("DS10") == ServerType::DS);
    CHECK(serverTypeFromId("Ss07") == ServerType::SS);
    CHECK(serverTypeFromId("BS") == ServerType::None);     // falta o número
    CHECK(serverTypeFromId("BSX1") == ServerType::None);
    CHECK(serverTypeFromId("T1") == ServerType::None);
    // Só tarefa periódica vira servidor (o B2 os define como periódicos).
    CHECK(parse("RM;2;1\nBS01;FF0000;0;1;0\n").config.tasks[0].server == ServerType::None);

    // Prazo: vazio ou 0 => período, com aviso (A3.2, D8); maior que o período => aviso.
    const ParseResult d = parse("RM;2;1\n1;FF0000;0;1;4;\n2;00FF00;0;1;5;0\n3;0000FF;0;5;4;8\n");
    CHECK(d.ok());
    CHECK_EQ(d.config.tasks[0].deadline, 4);
    CHECK_EQ(d.config.tasks[1].deadline, 5);
    CHECK(hasMessage(d.warnings, {"Linha 2", "prazo", "Usando o período (4)"}));
    CHECK(hasMessage(d.warnings, {"Linha 4", "prazo (8)", "maior que o período"}));
    CHECK(hasMessage(d.warnings, {"Linha 4", "duração (5)", "maior que o período"}));
}

// P14: ida e volta parseConfig -> serializeConfig -> parseConfig.
static void testParserRoundTrip() {
    const ParseResult first = parse("edf;3;2\n1;ff0000;0;1;4;\n2;;1;2;6;5;a;b;c\n3;00FF00;0;1;0;\n");
    CHECK(first.ok());
    const std::string text = parser::serializeConfig(first.config);
    const ParseResult second = parse(text);
    CHECK(second.ok());
    CHECK_EQ(parser::serializeConfig(second.config), text);
    CHECK_EQ(second.config.algorithm, std::string("EDF"));
    CHECK_EQ(second.config.quantum, 3);
    CHECK_EQ(second.config.cpuCount, 2);
    CHECK_EQ(second.config.tasks[0].deadline, 4);                    // prazo vazio => período
    CHECK_EQ(second.config.tasks[1].rawEvents, std::string("a;b;c"));  // ';' internos preservados
    CHECK_EQ(second.config.tasks[1].color, first.config.tasks[1].color);  // cor automática fixada
    CHECK(second.config.tasks[2].kind == TaskKind::Aperiodic);       // aperiódica continua aperiódica [B1.2]
    CHECK_EQ(second.config.tasks[2].deadline, 0);                    // sem prazo (D32)
    CHECK(hasMessage(first.warnings, {"Linha 3", "lista de eventos"}));

    // Esporádica: período negativo e lista de instantes voltam iguais (a lista
    // fica como foi escrita, D30; os instantes, ordenados, D31).
    const ParseResult sporadic = parse("RM;2;1\nS;FF0000;2;1;-4;;8,0\n");
    CHECK(sporadic.ok());
    const ParseResult again = parse(parser::serializeConfig(sporadic.config));
    CHECK(again.ok());
    CHECK_EQ(parser::serializeConfig(again.config), parser::serializeConfig(sporadic.config));
    CHECK(again.config.tasks[0].kind == TaskKind::Sporadic);
    CHECK_EQ(again.config.tasks[0].period, -4);
    CHECK_EQ(again.config.tasks[0].deadline, 4);
    CHECK(again.config.tasks[0].sporadicOffsets == std::vector<Tick>({0, 8}));
}

// Etapa B1 — aperiódicas [B1.2] e esporádicas [B1.3] no parser (D31–D33).
static void testParserSporadic() {
    // Aperiódica sem prazo: período 0 guardado, prazo 0 = sem prazo (D32), sem aviso de prazo.
    const ParseResult a = parse("RM;2;1\nA;FF0000;3;2;0\n");
    CHECK(a.ok());
    CHECK(a.config.tasks[0].kind == TaskKind::Aperiodic && !a.config.tasks[0].ignored);
    CHECK_EQ(a.config.tasks[0].period, 0);
    CHECK_EQ(a.config.tasks[0].deadline, 0);
    CHECK(!hasMessage(a.warnings, {"Linha 2", "prazo"}));  // nenhum aviso de prazo na linha
    CHECK_EQ(firstRelease(a.config.tasks[0]), 3);  // ativada uma vez, no ingresso
    CHECK_EQ(activationLimit(a.config.tasks[0]), 1);

    // Esporádica válida: |periodo| = 5, instantes relativos ao ingresso (10).
    // Exemplo do enunciado: criada em 10, instante 0 => pronta em 10; 5 => 15.
    const ParseResult s = parse("RM;2;1\nE1;FF0000;10;1;-5;;0,5,12\n");
    CHECK(s.ok());
    const Task& e1 = s.config.tasks[0];
    CHECK(e1.kind == TaskKind::Sporadic && !e1.ignored);
    CHECK_EQ(e1.period, -5);                                    // guardado como veio
    CHECK(e1.sporadicOffsets == std::vector<Tick>({0, 5, 12}));
    CHECK_EQ(e1.rawEvents, std::string("0,5,12"));              // texto cru mantido (D30)
    CHECK_EQ(e1.deadline, 5);                                   // prazo vazio = |periodo| (D33)
    CHECK(hasMessage(s.warnings, {"Linha 2", "'E1'", "intervalo mínimo |periodo| (5)"}));
    CHECK(!hasMessage(s.warnings, {"lista de eventos"}));       // na esporádica a lista é interpretada
    CHECK_EQ(firstRelease(e1), 10);
    CHECK_EQ(activationLimit(e1), 3);
    const ParseResult later = parse("RM;2;1\nE1;FF0000;10;1;-5;;5\n");
    CHECK(later.ok() && firstRelease(later.config.tasks[0]) == 15);

    // Espaços e vírgula final são tolerados [A3.3.6]; prazo informado é mantido.
    const ParseResult spaced = parse("RM;2;1\nE1;FF0000;10;1;-5;3; 0 , 5 ,12 ,\n");
    CHECK(spaced.ok());
    CHECK(spaced.config.tasks[0].sporadicOffsets == std::vector<Tick>({0, 5, 12}));
    CHECK_EQ(spaced.config.tasks[0].deadline, 3);

    // Diferença exatamente igual ao mínimo é válida ("mínimo" inclui o próprio valor).
    CHECK(parse("RM;2;1\nE1;FF0000;0;1;-5;;0,5,10\n").ok());

    // Propriedade de tempo mínimo violada [B1.3] (D70): aviso com linha,
    // tarefa, os dois instantes, a distância e o mínimo [A3.3.6]; o arquivo
    // carrega [A3.3.7] e só a esporádica fica fora da simulação.
    const ParseResult close = parse("RM;2;1\nT1;00AA00;0;1;10;10\nE1;FF0000;0;1;-5;;0,4,10\n");
    CHECK(close.ok());
    CHECK(hasMessage(close.warnings, {"Linha 3", "'E1'", "0 e 4", "4 tick(s)", "|periodo| = 5"}));
    CHECK(hasMessage(close.warnings, {"Linha 3", "'E1'", "fora da simulação"}));
    CHECK(close.config.tasks[1].ignored);
    CHECK(hasMessage({close.config.tasks[1].ignoredReason}, {"intervalo mínimo", "= 5"}));
    CHECK(!close.config.tasks[0].ignored);                     // as demais tarefas seguem
    const ParseResult twoViolations = parse("RM;2;1\nE1;FF0000;0;1;-5;;0,4,6\n");
    CHECK(twoViolations.ok());
    int violationWarnings = 0;                                   // todas as violações de uma vez
    for (const std::string& w : twoViolations.warnings) {
        if (w.find("menos que o intervalo mínimo") != std::string::npos) ++violationWarnings;
    }
    CHECK_EQ(violationWarnings, 2);
    CHECK(parse("RM;2;1\nE1;FF0000;0;1;-2;;3,3\n").config.tasks[0].ignored);  // instante repetido: distância 0

    // Fora de ordem: ordena com aviso (D31) e verifica o mínimo na ordem crescente.
    const ParseResult unsorted = parse("RM;2;1\nE1;FF0000;0;1;-3;;9,0,4\n");
    CHECK(unsorted.ok());
    CHECK(unsorted.config.tasks[0].sporadicOffsets == std::vector<Tick>({0, 4, 9}));
    CHECK(hasMessage(unsorted.warnings, {"Linha 2", "'E1'", "ordenados", "0,4,9"}));
    CHECK(hasMessage(parse("RM;2;1\nE1;FF0000;0;1;-3;;6,0,4\n").warnings, {"4 e 6", "2 tick(s)"}));

    // Instante inválido: não inteiro, negativo, separador errado (';' em vez de ',').
    CHECK(hasMessage(parse("RM;2;1\nE1;FF0000;0;1;-5;;0,x,10\n").errors,
                     {"Linha 2", "'lista_eventos'", "'x'", "vírgula"}));
    CHECK(hasMessage(parse("RM;2;1\nE1;FF0000;0;1;-5;;-1,10\n").errors, {"'-1'"}));
    CHECK(hasMessage(parse("RM;2;1\nE1;FF0000;0;1;-5;;0;5\n").errors, {"'0;5'"}));

    // Duração maior que o intervalo mínimo: aviso, como na periódica.
    CHECK(hasMessage(parse("RM;2;1\nE1;FF0000;0;4;-3;;0,3\n").warnings, {"duração (4)", "maior que o período (3)"}));

    // Sem servidor: aviso informativo (um por arquivo) de que elas concorrem
    // direto com as periódicas (resposta do professor, 26/11/2026; D35).
    const ParseResult mixed = parse("EDF;2;2\n1;FF0000;0;1;4\nA;00FF00;0;1;0\nE;0000FF;0;1;-2;;0,2\n");
    CHECK(mixed.ok());
    CHECK(hasMessage(mixed.warnings, {"2 tarefa(s) aperiódica(s)/esporádica(s)", "nenhum servidor", "concorrem"}));
    CHECK(!hasMessage(parse(P1_TEXT).warnings, {"concorrem"}));  // só periódicas: sem aviso
}

// Robustez (testes.md §3): nada disso pode lançar exceção nem travar.
static void testParserRobustness() {
    CHECK(hasMessage(parse("").errors, {"vazio"}));
    CHECK(hasMessage(parse("   \n\t\n  \r\n").errors, {"vazio"}));

    // Só tarefas ignoradas (esporádicas sem instantes): o arquivo obedece ao
    // formato, então carrega [A3.3.7], com aviso, e a simulação termina no
    // instante 0. (No Projeto A o caso era "só aperiódicas"; no B elas são
    // simuladas, ver testAperiodicEngine.)
    const ParseResult allIgnored = parse("RM;2;1\n1;FF0000;0;1;-3;4\n2;00FF00;0;1;-3;4;\n");
    CHECK(allIgnored.ok());
    CHECK(hasMessage(allIgnored.warnings, {"Nenhuma tarefa para simular"}));
    Simulator empty;
    CHECK(empty.load(allIgnored.config));
    CHECK(empty.isFinished());
    CHECK_EQ(empty.runToEnd().ticks, 0);

    // Só aperiódicas: carregam e, sem servidor, disputam a CPU (D35). 1 CPU,
    // as duas idênticas (chave RM = prazo 4): uma executa em [0,1), a outra em
    // [1,2) (empate total: sorteio, A4.3); fim no instante 2.
    const ParseResult onlyAperiodic = parse("RM;2;1\n1;FF0000;0;1;0;4\n2;00FF00;0;1;0;4\n");
    CHECK(onlyAperiodic.ok());
    Simulator aperiodicOnly;
    CHECK(aperiodicOnly.load(onlyAperiodic.config));
    const RunSummary aperiodicEnd = aperiodicOnly.runToEnd();
    CHECK(aperiodicEnd.finished);
    CHECK_EQ(aperiodicEnd.ticks, 2);

    // Codificações do Bloco de Notas: UTF-16 ("Unicode", LE e BE, com BOM) e
    // ANSI (Windows-1252) são convertidas para UTF-8 com um aviso.
    auto utf16 = [](const std::string& ascii, bool bigEndian) {
        std::string out = bigEndian ? std::string{static_cast<char>(0xFE), static_cast<char>(0xFF)}
                                    : std::string{static_cast<char>(0xFF), static_cast<char>(0xFE)};
        for (char c : ascii) {
            const char zero = 0;
            out += bigEndian ? std::string{zero, c} : std::string{c, zero};
        }
        return out;
    };
    for (bool bigEndian : {false, true}) {
        const ParseResult r = parse(utf16("EDF;2;1\r\nT1;FF0000;0;1;4;4\r\n", bigEndian));
        CHECK(r.ok());
        CHECK_EQ(r.config.algorithm, std::string("EDF"));
        CHECK(r.config.tasks.size() == 1 && r.config.tasks[0].id == "T1");
        CHECK(hasMessage(r.warnings, {"UTF-16"}));
    }
    const ParseResult fromUtf8 = parse("EDF;2;1\nTarefa \xC3\xA7;FF0000;0;1;4;4\n");  // "ç" em UTF-8
    CHECK(fromUtf8.ok() && fromUtf8.warnings.empty());                              // UTF-8: sem aviso
    const ParseResult fromAnsi = parse("EDF;2;1\nTarefa \xE7;FF0000;0;1;4;4\n");       // "ç" em Windows-1252
    CHECK(fromAnsi.ok());
    CHECK(fromAnsi.config.tasks.size() == 1 && fromAnsi.config.tasks[0].id == fromUtf8.config.tasks[0].id);
    CHECK(hasMessage(fromAnsi.warnings, {"ANSI"}));

    // Linha de 1 MB (vai inteira para a lista de eventos).
    const ParseResult hugeLine = parse("RM;2;1\n1;FF0000;0;1;4;4;" + std::string(1 << 20, 'x') + "\n");
    CHECK(hugeLine.ok());
    CHECK_EQ(hugeLine.config.tasks[0].rawEvents.size(), static_cast<std::size_t>(1 << 20));

    // Bytes binários (todos os 256 valores, repetidos): erro, sem exceção.
    std::string binary;
    for (int i = 0; i < 4096; ++i) binary += static_cast<char>(i * 37);
    CHECK(!parse(binary).ok());

    // 100 000 tarefas sem cor carregam em tempo razoável (< 5 s, folgado).
    std::string big = "EDF;2;4\n";
    for (int i = 0; i < 100000; ++i) big += std::to_string(i) + ";;0;1;" + std::to_string(10 + i % 50) + "\n";
    const auto start = std::chrono::steady_clock::now();
    const ParseResult many = parse(big);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start).count();
    CHECK(many.ok());
    CHECK_EQ(many.config.tasks.size(), 100000u);
    CHECK(ms < 5000);
    std::cout << "  (parser: 100 000 tarefas em " << ms << " ms)\n";
}

// -----------------------------------------------------------------------------
// Motor (docs/testes.md §2 G1–G4, §4, §5, §6)
// -----------------------------------------------------------------------------

// Executa a configuração do instante 0 até o fim com makeNext em laço, sem a
// classe Simulator, para testar as regras isoladas. 'maxTicks' impede que um
// defeito deixe o teste rodando para sempre.
// Monta o sistema com readConfig, sem o teste de escalonabilidade [B3] (D58):
// os cenários do motor (G2, as figuras do capítulo, o fuzz) perdem prazo ou
// passam do teto de propósito, para testar o escalonamento em sobrecarga. O
// teste de admissão tem os próprios cenários (testAdmission*).
static std::vector<SystemSnapshot> runConfig(const std::string& text, uint64_t seed = 1,
                                             Tick maxTicks = 100000) {
    std::vector<SystemSnapshot> history;
    ParseResult parsed = parser::readConfig(text);
    if (!parsed.ok()) {
        ++g_checks;
        ++g_fails;
        std::cerr << "  configuração de teste inválida:\n" << text;
        for (const std::string& e : parsed.errors) std::cerr << "  " << e << "\n";
        return history;
    }
    parsed.config.seed = seed;
    history.push_back(initState(parsed.config));
    while (!finished(history.back()) && history.back().tick < maxTicks) {
        history.push_back(makeNext(history.back()));
    }
    return history;
}

// Executa uma Config já lida (ex.: por parseConfig, com o teste de
// escalonabilidade aplicado) do instante 0 até o fim, como runConfig.
static std::vector<SystemSnapshot> runConfigParsed(const Config& config, Tick maxTicks = 100000) {
    std::vector<SystemSnapshot> history{initState(config)};
    while (!finished(history.back()) && history.back().tick < maxTicks) {
        history.push_back(makeNext(history.back()));
    }
    return history;
}

// Imprime uma linha por instante: quem ocupa cada CPU em [k, k+1) e as
// ocorrências de x = k (docs/testes.md §1). Usada para depurar e para o
// relatório da fase: 'sim_tests --grid'.
static void printGrid(const std::vector<SystemSnapshot>& history, Tick maxTicks) {
    for (const SystemSnapshot& s : history) {
        if (s.tick >= maxTicks) break;
        std::string line = std::to_string(s.tick);
        line.insert(0, 4 - std::min<std::size_t>(4, line.size()), ' ');
        line += " |";
        for (int c = 0; c < static_cast<int>(s.cpus.size()); ++c) {
            std::string id = taskOn(history, s.tick, c);
            line += " " + std::string(id.size() < 3 ? 3 - id.size() : 0, ' ') + id;
        }
        line += " |";
        for (const Occurrence& o : s.occurrences) {
            line += " " + std::string(occurrenceName(o.type));
            if (o.taskIndex >= 0) line += "(" + s.tasks[o.taskIndex].id + ")";
            else if (o.cpuIndex >= 0) line += "(CPU" + std::to_string(o.cpuIndex + 1) + ")";
            if (!o.note.empty()) line += "[" + o.note + "]";
        }
        std::cout << line << "\n";
    }
}

// Nota da ocorrência 'type' da tarefa 'taskIndex' no instante 'tick' ("?" se não houver).
static std::string occNote(const std::vector<SystemSnapshot>& history, Tick tick,
                           OccurrenceType type, int taskIndex) {
    for (const Occurrence& o : history[static_cast<std::size_t>(tick)].occurrences) {
        if (o.type == type && o.taskIndex == taskIndex) return o.note;
    }
    return "?";
}

// Grade da CPU 'cpu' nos ticks [0, n) como "1 1 2 - ..." (compara com testes.md).
static std::string gridOf(const std::vector<SystemSnapshot>& history, int cpu, Tick n) {
    std::string out;
    for (Tick k = 0; k < n && k < static_cast<Tick>(history.size()); ++k) {
        if (!out.empty()) out += ' ';
        out += taskOn(history, k, cpu);
    }
    return out;
}

// Ocorrências do tipo 'type' (da tarefa 'taskIndex', -1 = qualquer) em [from, to).
static int countOccIn(const std::vector<SystemSnapshot>& history, OccurrenceType type,
                      int taskIndex, Tick from, Tick to) {
    int count = 0;
    for (Tick k : occTicks(history, type, taskIndex)) {
        if (k >= from && k < to) ++count;
    }
    return count;
}

// Invariante 6 (testes.md §4): ao final, cada tarefa simulada liberou e
// concluiu exatamente L ocorrências, com L Arrival, L Termination,
// 1 TaskFinished e runTicks = L · duração [A4.4] (D6). L = activationLimit:
// 10 na periódica, 1 na aperiódica, nº de instantes na esporádica (Etapa B1).
static std::vector<std::string> checkFinalState(const std::vector<SystemSnapshot>& history) {
    std::vector<std::string> errors;
    if (history.empty()) return {"histórico vazio"};
    const SystemSnapshot& last = history.back();
    if (!finished(last)) errors.push_back("a simulação não terminou (instante " + std::to_string(last.tick) + ")");
    for (int i = 0; i < static_cast<int>(last.tasks.size()); ++i) {
        const Task& t = last.tasks[i];
        if (t.ignored) continue;
        if (isServer(t)) {
            // Servidor (D46, D47): termina uma vez só, sem ocorrência pendente;
            // o PS/DS/SS depois de pelo menos 10 ativações (Q-B9).
            if (t.state != TaskState::Terminated || !t.jobs.empty() ||
                countOcc(history, OccurrenceType::TaskFinished, i) != 1 ||
                (usesBudget(t) && t.released < PERIODIC_ACTIVATION_LIMIT)) {
                errors.push_back("estado final errado do servidor " + t.id);
            }
            continue;
        }
        const int L = activationLimit(t);
        if (t.released != L || t.completed != L ||
            countOcc(history, OccurrenceType::Arrival, i) != L ||
            countOcc(history, OccurrenceType::Termination, i) != L ||
            countOcc(history, OccurrenceType::TaskFinished, i) != 1 ||
            t.runTicks != L * t.duration || t.state != TaskState::Terminated || !t.jobs.empty()) {
            errors.push_back("invariante 6: estado final errado da tarefa " + t.id);
        }
    }
    return errors;
}

// Mesmo histórico, snapshot a snapshot (serialização completa)? Invariante 9.
static bool sameHistory(const std::vector<SystemSnapshot>& a, const std::vector<SystemSnapshot>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t k = 0; k < a.size(); ++k) {
        if (serializeSnapshot(a[k]) != serializeSnapshot(b[k])) return false;
    }
    return true;
}

static const std::string G1_TEXT = "RM;2;1\n1;FF0000;0;1;4;4\n2;0000FF;0;2;6;6\n";
static const std::string G2_TASKS = "1;FF0000;0;2;5;5\n2;0000FF;0;4;7;7\n";
static const std::string G3_TEXT = "EDF;2;2\n1;FF0000;0;2;4;4\n2;00FF00;0;2;4;4\n3;0000FF;0;2;4;4\n";
static const std::string G4_TEXT = "EDF;2;1\n1;FF0000;0;3;10;10\n2;0000FF;1;3;10;9\n";

// G1 — RM, 1 CPU, folgado; também valida CPU desligada.
static void testGoldenG1() {
    const std::vector<SystemSnapshot> h = runConfig(G1_TEXT);
    const int T1 = 0, T2 = 1;
    CHECK_EQ(gridOf(h, 0, 12), std::string("1 2 2 - 1 - 2 2 1 - - -"));
    CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, -1), 0);
    CHECK_EQ(countOcc(h, OccurrenceType::Preemption, -1), 0);
    CHECK(occTicks(h, OccurrenceType::Termination, T1).size() >= 3);
    CHECK(occTicks(h, OccurrenceType::Termination, T2).size() >= 2);
    CHECK(occTicks(h, OccurrenceType::Termination, T1)[2] == 9);
    CHECK(occTicks(h, OccurrenceType::Termination, T2)[1] == 8);
    CHECK_EQ(h[12].cpus[0].ticksOff, 5);  // CPU1 desligada em 3, 5, 9, 10 e 11
    CHECK(noViolations(checkInvariants(h)));
    CHECK(noViolations(checkFinalState(h)));

    // Ocorrências nos instantes exatos (A2.2, Q5) e CPU ligando/desligando (A1.2).
    CHECK(occTicks(h, OccurrenceType::Arrival, T1).size() >= 4);
    CHECK(occTicks(h, OccurrenceType::Arrival, T2).size() >= 3);
    CHECK(occTicks(h, OccurrenceType::Arrival, T1)[1] == 4 && occTicks(h, OccurrenceType::Arrival, T1)[3] == 12);
    CHECK(occTicks(h, OccurrenceType::Arrival, T2)[1] == 6 && occTicks(h, OccurrenceType::Arrival, T2)[2] == 12);
    CHECK(occTicks(h, OccurrenceType::Termination, T1)[0] == 1 && occTicks(h, OccurrenceType::Termination, T1)[1] == 5);
    CHECK(occTicks(h, OccurrenceType::Termination, T2)[0] == 3);
    CHECK(occTicks(h, OccurrenceType::CpuOff, -1).size() >= 3);
    CHECK(occTicks(h, OccurrenceType::CpuOff, -1)[0] == 3 && occTicks(h, OccurrenceType::CpuOff, -1)[2] == 9);
    CHECK(occTicks(h, OccurrenceType::CpuOn, -1).size() >= 3);
    CHECK(occTicks(h, OccurrenceType::CpuOn, -1)[0] == 4 && occTicks(h, OccurrenceType::CpuOn, -1)[2] == 12);
    CHECK_EQ(countOcc(h, OccurrenceType::TieBreakDraw, -1), 0);
    CHECK_EQ(countOcc(h, OccurrenceType::Migration, -1), 0);

    // Contadores no instante 12.
    CHECK_EQ(h[12].cpus[0].ticksBusy, 7);
    CHECK_EQ(h[12].tasks[T1].released, 4);
    CHECK_EQ(h[12].tasks[T1].completed, 3);
    CHECK_EQ(h[12].tasks[T2].released, 3);
    CHECK_EQ(h[12].tasks[T2].completed, 2);
    CHECK_EQ(h[12].tasks[T1].runTicks, 3);
    CHECK_EQ(h[12].tasks[T2].runTicks, 4);
    CHECK_EQ(h[12].tasks[T2].waitTicks, 1);  // só esperou em [0,1)
    CHECK_EQ(h[3].tasks[T2].state, TaskState::Dormant);
    CHECK_EQ(h[2].tasks[T2].jobs.front().remaining, 1);
}

// G2 — RM x EDF, 1 CPU, utilização alta: o RM perde prazo, o EDF não.
static void testGoldenG2() {
    const int T1 = 0, T2 = 1;
    const std::vector<SystemSnapshot> rm = runConfig("RM;2;1\n" + G2_TASKS);
    CHECK_EQ(gridOf(rm, 0, 14), std::string("1 1 2 2 2 1 1 2 2 2 1 1 2 2"));
    CHECK(occTicks(rm, OccurrenceType::Preemption, T2).front() == 5);   // T1 preempta T2 em 5
    CHECK(occTicks(rm, OccurrenceType::DeadlineMiss, T2).front() == 7); // prazo absoluto 7, falta 1
    CHECK(occTicks(rm, OccurrenceType::Termination, T2).front() == 8);  // 1ª ocorrência de T2 termina em 8
    CHECK_EQ(occNote(rm, 7, OccurrenceType::Arrival, T2), std::string("enfileirada"));
    CHECK_EQ(rm[7].tasks[T2].jobs.size(), 2u);                         // 2ª ocorrência na fila (D5)
    CHECK_EQ(countOccIn(rm, OccurrenceType::DeadlineMiss, T1, 0, 14), 0);
    CHECK(occTicks(rm, OccurrenceType::Termination, T2)[1] == 14);      // termina no prazo: não perde
    CHECK_EQ(countOccIn(rm, OccurrenceType::DeadlineMiss, T2, 14, 15), 0);
    CHECK(noViolations(checkInvariants(rm)));
    CHECK(noViolations(checkFinalState(rm)));

    const std::vector<SystemSnapshot> edf = runConfig("EDF;2;1\n" + G2_TASKS);
    CHECK_EQ(gridOf(edf, 0, 14), std::string("1 1 2 2 2 2 1 1 2 2 2 2 1 1"));
    CHECK_EQ(countOccIn(edf, OccurrenceType::DeadlineMiss, -1, 0, 14), 0);
    CHECK_EQ(countOccIn(edf, OccurrenceType::Preemption, -1, 0, 14), 0);
    CHECK(occTicks(edf, OccurrenceType::Termination, T2)[0] == 6);
    CHECK(occTicks(edf, OccurrenceType::Termination, T1)[1] == 8);
    CHECK(occTicks(edf, OccurrenceType::Termination, T2)[1] == 12);
    CHECK(noViolations(checkInvariants(edf)));
    CHECK(noViolations(checkFinalState(edf)));
}

// G3 — EDF, 2 CPUs, empate total: sorteio determinístico (A4.3, D14).
static void testGoldenG3() {
    for (uint64_t seed : {1ULL, 2ULL}) {
        const std::vector<SystemSnapshot> h = runConfig(G3_TEXT, seed);
        int running0 = 0;
        for (const Task& t : h[0].tasks) running0 += t.state == TaskState::Running ? 1 : 0;
        CHECK_EQ(running0, 2);                                            // uma em cada CPU
        CHECK_EQ(countOccIn(h, OccurrenceType::TieBreakDraw, -1, 0, 1), 2); // uma por escolhida
        // Ticks 2 e 3: só a que não foi sorteada executa, na CPU1; CPU2 desligada.
        int third = -1;
        for (int i = 0; i < 3; ++i) {
            if (h[0].tasks[i].state == TaskState::Ready) third = i;
        }
        CHECK(third >= 0);
        CHECK_EQ(h[2].cpus[0].taskIndex, third);
        CHECK_EQ(h[3].cpus[0].taskIndex, third);
        CHECK_EQ(taskOn(h, 2, 1), std::string("-"));
        CHECK(std::find(occTicks(h, OccurrenceType::CpuOff, -1).begin(),
                        occTicks(h, OccurrenceType::CpuOff, -1).end(), 2) != occTicks(h, OccurrenceType::CpuOff, -1).end());
        CHECK_EQ(countOccIn(h, OccurrenceType::TieBreakDraw, -1, 2, 3), 0); // um só candidato
        CHECK_EQ(countOccIn(h, OccurrenceType::TieBreakDraw, -1, 4, 5), 2); // em 4, novo sorteio
        CHECK_EQ(h[8].cpus[1].ticksOff, 4);                                 // CPU2 em [0,8)
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
        CHECK(sameHistory(h, runConfig(G3_TEXT, seed)));                    // determinismo (inv. 9)
    }
}

// G4 — desempate (1): quem está executando continua (A4.3).
static void testGoldenG4() {
    const std::vector<SystemSnapshot> h = runConfig(G4_TEXT);
    CHECK_EQ(gridOf(h, 0, 10), std::string("1 1 1 2 2 2 - - - -"));
    CHECK_EQ(countOccIn(h, OccurrenceType::Preemption, -1, 0, 10), 0);
    CHECK_EQ(countOcc(h, OccurrenceType::TieBreakDraw, -1), 0);
    CHECK_EQ(h.back().tasks[1].firstStart, 3);
    CHECK(noViolations(checkInvariants(h)));
    CHECK(noViolations(checkFinalState(h)));

    // G4b — isola o critério (1). No G4 acima, T1 também venceria pelo
    // critério (3) (chegou antes). Aqui (RM, 1 CPU) as duas têm período 10
    // (chave empatada); em 2, T2 chega com prazo absoluto 7 < 10 de T1, então
    // o critério (2) escolheria T2, mas o (1) mantém T1, que já executa.
    const std::vector<SystemSnapshot> b = runConfig("RM;2;1\n1;FF0000;0;4;10;10\n2;00FF00;2;2;10;5\n");
    CHECK_EQ(gridOf(b, 0, 7), std::string("1 1 1 1 2 2 -"));
    CHECK_EQ(countOccIn(b, OccurrenceType::Preemption, -1, 0, 10), 0);
    CHECK_EQ(countOccIn(b, OccurrenceType::DeadlineMiss, -1, 0, 10), 0);  // T2 termina em 6 < 7
    CHECK(noViolations(checkInvariants(b)));
}

// Extensibilidade (A4.2, testes.md §6): um algoritmo novo registrado de
// FORA do núcleo, sem nenhuma alteração no Simulator nem no parser.
static Tick fifoKey(const Task& t) { return t.jobs.front().release; }  // ocorrência mais antiga primeiro
static PriorityGroups scheduleFIFO(const SystemSnapshot& s) { return orderAndGroup(s, fifoKey); }

static void testFifoExtensibility() {
    registerScheduler("FIFO", scheduleFIFO);
    const std::string text = "fifo;2;1\n1;FF0000;0;2;5;5\n2;0000FF;1;1;3;3\n";
    const ParseResult parsed = parser::parseConfig(text);
    CHECK(parsed.ok());                                       // (a) o parser aceita o nome novo
    CHECK_EQ(parsed.config.algorithm, std::string("FIFO"));
    const std::vector<SystemSnapshot> h = runConfig(text);    // (b) o motor executa sem mudança
    // Em 1, T2 chega com período menor (RM a escolheria), mas FIFO mantém T1.
    CHECK_EQ(gridOf(h, 0, 3), std::string("1 1 2"));
    CHECK(noViolations(checkInvariants(h)));
    CHECK(noViolations(checkFinalState(h)));
}

// Gerador de números do fuzz: splitmix64 com estado próprio do teste (o
// núcleo não usa nada parecido; lá o sorteio é o tieHash sem estado). Semente
// fixa => o fuzz é reproduzível: uma falha sempre volta igual.
static uint64_t fuzzNext(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

// Inteiro uniforme em [lo, hi].
static int fuzzRange(uint64_t& state, int lo, int hi) {
    return lo + static_cast<int>(fuzzNext(state) % static_cast<uint64_t>(hi - lo + 1));
}

// Fuzz (testes.md §5): 'systems' sistemas aleatórios com 1–12 tarefas,
// período em [2,20], duração em [1,período], ingresso em [0,10], prazo em
// [1, 2·período], 1–4 CPUs, RM ou EDF e semente aleatória. Cada um roda até
// o fim, e as invariantes 1–8 são verificadas em TODOS os snapshots; a 9
// (determinismo) a cada 50 sistemas, rodando de novo. Na primeira falha,
// imprime a configuração que a reproduz e para.
static void testFuzz(int systems) {
    uint64_t state = 20261109;  // data da defesa do A: só uma semente fixa
    int failures = 0;
    long long snapshots = 0;
    for (int n = 0; n < systems && failures == 0; ++n) {
        const int taskCount = fuzzRange(state, 1, 12);
        const int cpuCount = fuzzRange(state, 1, 4);
        std::string text = std::string(fuzzRange(state, 0, 1) ? "EDF" : "RM") + ";2;" +
                           std::to_string(cpuCount) + "\n";
        for (int i = 0; i < taskCount; ++i) {
            const int period = fuzzRange(state, 2, 20);
            const int duration = fuzzRange(state, 1, period);
            const int arrival = fuzzRange(state, 0, 10);
            const int deadline = fuzzRange(state, 1, 2 * period);
            text += "T" + std::to_string(i) + ";;" + std::to_string(arrival) + ";" +
                    std::to_string(duration) + ";" + std::to_string(period) + ";" +
                    std::to_string(deadline) + "\n";
        }
        const uint64_t seed = fuzzNext(state);

        const std::vector<SystemSnapshot> h = runConfig(text, seed);
        snapshots += static_cast<long long>(h.size());
        std::vector<std::string> problems = checkInvariants(h);
        for (const std::string& p : checkFinalState(h)) problems.push_back(p);
        if (n % 50 == 0 && !sameHistory(h, runConfig(text, seed))) {
            problems.push_back("invariante 9: duas execuções deram históricos diferentes");
        }
        if (!problems.empty()) {
            ++failures;
            std::cerr << "  fuzz: sistema " << n << " (semente " << seed << ") falhou:\n" << text;
            for (std::size_t k = 0; k < problems.size() && k < 5; ++k) std::cerr << "    " << problems[k] << "\n";
        }
    }
    CHECK_EQ(failures, 0);
    std::cout << "  (fuzz: " << systems << " sistemas, " << snapshots << " snapshots verificados)\n";
}

// -----------------------------------------------------------------------------
// Histórico, navegação e edição (docs/testes.md G5, G6, invariante 10)
// -----------------------------------------------------------------------------

// Carrega um texto de configuração num Simulator novo, sem o teste de
// escalonabilidade (readConfig, D58), como runConfig.
static Simulator loadSim(const std::string& text) {
    Simulator sim;
    ParseResult parsed = parser::readConfig(text);
    CHECK(parsed.ok());
    CHECK(sim.load(parsed.config));
    return sim;
}

// Edição pronta para uma tarefa (ou para o sistema, com taskIndex = -1).
static Edit makeEdit(EditKind kind, int taskIndex = -1, long long value = 0, const std::string& text = "") {
    Edit e;
    e.kind = kind;
    e.taskIndex = taskIndex;
    e.value = value;
    e.text = text;
    return e;
}

// Texto de TODO o histórico + cursor: para provar que algo não mudou nada.
static std::string fingerprint(const Simulator& sim) {
    std::string out = "cursor=" + std::to_string(sim.cursor()) + "\n";
    for (const SystemSnapshot& s : sim.history()) out += serializeSnapshot(s);
    return out;
}

// Edição que deve ser recusada: ok = false, motivo com 'reasonPart', e
// histórico e cursor exatamente como estavam.
static void expectRefused(Simulator& sim, const Edit& edit, const std::string& reasonPart) {
    const std::string before = fingerprint(sim);
    const EditResult result = sim.applyEdit(edit);
    CHECK(!result.ok);
    CHECK(!result.message.empty());
    CHECK(result.message.find(reasonPart) != std::string::npos);
    if (result.message.find(reasonPart) == std::string::npos) std::cerr << "  mensagem: " << result.message << "\n";
    CHECK(fingerprint(sim) == before);
}

// Avança até o cursor chegar a 'k'.
static void stepTo(Simulator& sim, std::size_t k) {
    while (sim.cursor() < k && sim.stepForward()) {
    }
}

// G5 — suspender em 4 e retomar em 9, sobre G1 (A3.4, D15, D28).
static void testGoldenG5() {
    const int T1 = 0, T2 = 1;
    Simulator sim = loadSim(G1_TEXT);
    stepTo(sim, 4);
    CHECK(sim.applyEdit(makeEdit(EditKind::Suspend, T1)).ok);
    CHECK_EQ(sim.history().size(), 5u);                      // futuro descartado (D15)
    CHECK_EQ(sim.cursor(), 4u);
    CHECK(sim.history()[4].tasks[T1].state == TaskState::Suspended);
    CHECK_EQ(countOccIn(sim.history(), OccurrenceType::ManualEdit, T1, 4, 5), 1);
    CHECK(!sim.history()[4].cpus[0].on);                     // CPU desligada no tick 4

    stepTo(sim, 9);
    CHECK(sim.applyEdit(makeEdit(EditKind::Resume, T1)).ok);
    stepTo(sim, 12);
    const std::vector<SystemSnapshot>& h = sim.history();
    std::string grid;
    for (Tick k = 4; k < 12; ++k) grid += (grid.empty() ? "" : " ") + taskOn(h, k, 0);
    CHECK_EQ(grid, std::string("- - 2 2 - 1 1 -"));
    CHECK(occTicks(h, OccurrenceType::DeadlineMiss, T1) == std::vector<Tick>({8}));  // ocorrência 2 (prazo 8)
    CHECK_EQ(occNote(h, 8, OccurrenceType::Arrival, T1), std::string("enfileirada"));  // ocorrência 3, ainda suspensa
    CHECK(occTicks(h, OccurrenceType::Termination, T1) == std::vector<Tick>({1, 10, 11}));  // 2ª em 10, 3ª em 11 (prazo 12)
    CHECK(occTicks(h, OccurrenceType::Termination, T2) == std::vector<Tick>({3, 8}));  // T2 não é afetada
    CHECK(noViolations(checkInvariants(h)));

    // Recusas: nada muda em nenhuma delas.
    Simulator done = loadSim(G1_TEXT);
    done.runToEnd();
    expectRefused(done, makeEdit(EditKind::Suspend, T1), "já terminou");
    Simulator early = loadSim(G1_TEXT);
    stepTo(early, 2);
    expectRefused(early, makeEdit(EditKind::SetArrival, T1, 5), "já ingressou");
    stepTo(early, 4);  // T1 tem ocorrência pendente (duração 1)
    expectRefused(early, makeEdit(EditKind::SetRemaining, T1, 0), "entre 1 e 1");
    expectRefused(early, makeEdit(EditKind::SetRemaining, T1, 2), "entre 1 e 1");
    expectRefused(early, makeEdit(EditKind::SetCpuCount, -1, 0), "entre 1 e 64");
    expectRefused(early, makeEdit(EditKind::SetCpuCount, -1, MAX_CPUS + 1), "entre 1 e 64");
    Edit duplicate = makeEdit(EditKind::AddTask);
    duplicate.newTask.id = "1";
    duplicate.newTask.arrival = 10;
    duplicate.newTask.duration = 1;
    duplicate.newTask.period = 5;
    expectRefused(early, duplicate, "já é usado");
}

// G6 — retroceder/avançar e edição no passado (A1.5.2, invariante 10).
static void testGoldenG6() {
    const std::vector<SystemSnapshot> direct = runConfig(G3_TEXT);
    Simulator sim = loadSim(G3_TEXT);
    for (int i = 0; i < 30; ++i) sim.stepForward();
    const std::string afterFirstPass = fingerprint(sim);
    for (int i = 0; i < 30; ++i) sim.stepBack();
    CHECK_EQ(sim.cursor(), 0u);
    CHECK(!sim.stepBack());                                  // não passa do instante 0
    for (int i = 0; i < 30; ++i) sim.stepForward();
    CHECK(fingerprint(sim) == afterFirstPass);               // invariante 10
    bool sameAsDirect = true;
    for (std::size_t k = 0; k <= 30; ++k) {
        sameAsDirect = sameAsDirect && serializeSnapshot(sim.history()[k]) == serializeSnapshot(direct[k]);
    }
    CHECK(sameAsDirect);

    // jumpTo para trás e para a frente; o relógio acompanha o cursor.
    for (Tick k : {5, 25, 0, 30, 38}) {  // G3 termina no instante 40
        CHECK(sim.jumpTo(k).message.empty());
        CHECK_EQ(sim.current().tick, k);
    }
    CHECK(!sim.jumpTo(-1).message.empty());
    CHECK(sim.jumpTo(1000000).message.find("termina no instante 40") != std::string::npos);
    CHECK(sim.isFinished());

    // Editar no passado: futuro descartado e nova linha do tempo determinística.
    auto editAt10 = [](Simulator& s) {
        s.jumpTo(10);
        CHECK(s.applyEdit(makeEdit(EditKind::Suspend, 0)).ok);
        CHECK_EQ(s.history().size(), 11u);
        for (int i = 0; i < 20; ++i) s.stepForward();
    };
    Simulator a = loadSim(G3_TEXT), b = loadSim(G3_TEXT);
    a.runToEnd();
    editAt10(a);
    editAt10(b);
    CHECK(fingerprint(a) == fingerprint(b));
    CHECK(noViolations(checkInvariants(a.history())));

    // reset volta ao instante 0 e descarta o resto.
    a.reset();
    CHECK_EQ(a.history().size(), 1u);
    CHECK_EQ(a.current().tick, 0);
}

// Cada tipo de edição: o caminho aceito e as recusas principais (design §9).
static void testEditKinds() {
    const int T1 = 0, T2 = 1;

    // Duas edições no MESMO instante: a 2ª não pode apagar a 1ª.
    Simulator two = loadSim(G1_TEXT);
    stepTo(two, 4);
    CHECK(two.applyEdit(makeEdit(EditKind::Suspend, T1)).ok);
    CHECK(two.applyEdit(makeEdit(EditKind::SetQuantum, -1, 5)).ok);
    CHECK(two.current().tasks[T1].state == TaskState::Suspended);
    CHECK_EQ(two.current().quantum, 5);
    CHECK_EQ(countOccIn(two.history(), OccurrenceType::ManualEdit, -1, 4, 5), 2);

    // Edição no instante 0 (não existe history[-1]: parte da Config).
    Simulator zero = loadSim(G1_TEXT);
    CHECK(zero.applyEdit(makeEdit(EditKind::SetCpuCount, -1, 2)).ok);
    CHECK_EQ(zero.current().cpus.size(), 2u);
    CHECK(zero.current().tasks[T2].state == TaskState::Running);  // as duas executam já em 0
    CHECK(zero.applyEdit(makeEdit(EditKind::Suspend, T2)).ok);
    CHECK_EQ(zero.current().cpus.size(), 2u);                     // a 1ª edição continua valendo
    CHECK(noViolations(checkInvariants(zero.history())));

    // SetRemaining (G2: T2 tem duração 4) e ForceFinish / Remove.
    Simulator s = loadSim("RM;2;1\n" + G2_TASKS);
    stepTo(s, 2);
    CHECK(s.applyEdit(makeEdit(EditKind::SetRemaining, T2, 1)).ok);
    s.stepForward();
    CHECK_EQ(occTicks(s.history(), OccurrenceType::Termination, T2).front(), 3);  // terminou antes
    CHECK(s.applyEdit(makeEdit(EditKind::ForceFinish, T1)).ok);
    CHECK(s.current().tasks[T1].state == TaskState::Terminated);
    CHECK_EQ(countOccIn(s.history(), OccurrenceType::TaskFinished, T1, 3, 4), 1);
    expectRefused(s, makeEdit(EditKind::ForceFinish, T1), "já terminou");
    CHECK(s.applyEdit(makeEdit(EditKind::Remove, T2)).ok);
    CHECK(s.isFinished());
    expectRefused(s, makeEdit(EditKind::Resume, 7), "inexistente");

    // ActivateNow, SetArrival, SetDuration, SetPeriod, SetDeadline.
    Simulator p = loadSim("RM;2;1\n1;FF0000;0;1;10;10\n2;00FF00;5;1;10;10\n");
    stepTo(p, 2);                                             // T1 dormente, T2 ainda não chegou
    expectRefused(p, makeEdit(EditKind::ActivateNow, T2), "ainda não ingressou");
    CHECK(p.applyEdit(makeEdit(EditKind::ActivateNow, T1)).ok);
    CHECK_EQ(occNote(p.history(), 2, OccurrenceType::Arrival, T1), std::string("ativação manual"));
    CHECK_EQ(p.current().tasks[T1].nextRelease, 12);           // o período passa a contar daqui
    expectRefused(p, makeEdit(EditKind::SetArrival, T2, 1), "passado");
    CHECK(p.applyEdit(makeEdit(EditKind::SetArrival, T2, 2)).ok);  // ingresso = agora: ativa já
    CHECK(p.current().tasks[T2].state != TaskState::NotArrived);
    CHECK(p.applyEdit(makeEdit(EditKind::SetDuration, T1, 3)).ok);
    CHECK_EQ(p.current().tasks[T1].jobs.front().duration, 1);  // a corrente não muda
    expectRefused(p, makeEdit(EditKind::SetDuration, T1, 0), "entre 1");
    CHECK(p.applyEdit(makeEdit(EditKind::SetPeriod, T1, 4)).ok);
    CHECK_EQ(p.current().tasks[T1].nextRelease, 6);            // última ativação (2) + 4
    p.stepForward();
    p.stepForward();                                          // instante 4: T2 ainda pendente?
    Simulator d = loadSim("RM;2;1\n1;FF0000;0;5;20;20\n");
    stepTo(d, 3);
    CHECK(d.applyEdit(makeEdit(EditKind::SetDeadline, T1, 2)).ok);  // prazo absoluto vira 2 < 3
    CHECK_EQ(countOccIn(d.history(), OccurrenceType::DeadlineMiss, T1, 3, 4), 1);  // perda registrada agora
    CHECK(noViolations(checkInvariants(p.history())));
    CHECK(noViolations(checkInvariants(d.history())));

    // SetColor (mesmas regras do arquivo, D17).
    Simulator c = loadSim(G1_TEXT);
    CHECK(c.applyEdit(makeEdit(EditKind::SetColor, T1, 0, "#00aa00")).ok);
    CHECK_EQ(c.current().tasks[T1].color, std::string("00AA00"));
    expectRefused(c, makeEdit(EditKind::SetColor, T1, 0, "0000ff"), "já é usada");
    expectRefused(c, makeEdit(EditKind::SetColor, T1, 0, "101010"), "escura");
    expectRefused(c, makeEdit(EditKind::SetColor, T1, 0, "FAFAFA"), "clara");
    expectRefused(c, makeEdit(EditKind::SetColor, T1, 0, "GG0000"), "RRGGBB");

    // SetAlgorithm, SetQuantum, SetSeed.
    CHECK(c.applyEdit(makeEdit(EditKind::SetAlgorithm, -1, 0, "edf")).ok);
    CHECK_EQ(c.current().algorithm, std::string("EDF"));
    expectRefused(c, makeEdit(EditKind::SetAlgorithm, -1, 0, "XYZ"), "disponíveis");
    expectRefused(c, makeEdit(EditKind::SetQuantum, -1, -1), "quantum");
    CHECK(c.applyEdit(makeEdit(EditKind::SetQuantum, -1, 0)).ok);
    CHECK(c.applyEdit(makeEdit(EditKind::SetSeed, -1, 7)).ok);
    CHECK_EQ(c.current().seed, 7u);
    expectRefused(c, makeEdit(EditKind::SetSeed, -1, -1), "semente");

    // SetCpuCount: ao reduzir, quem estava na CPU removida é preemptada.
    Simulator m = loadSim(G3_TEXT);
    stepTo(m, 1);
    CHECK(m.applyEdit(makeEdit(EditKind::SetCpuCount, -1, 1)).ok);
    CHECK_EQ(m.current().cpus.size(), 1u);
    CHECK_EQ(countOccIn(m.history(), OccurrenceType::Preemption, -1, 1, 2), 1);
    CHECK_EQ(occNote(m.history(), 1, OccurrenceType::Preemption, m.history()[0].cpus[1].taskIndex),
             std::string("CPU removida"));
    CHECK(m.applyEdit(makeEdit(EditKind::SetCpuCount, -1, 3)).ok);  // ao aumentar, as 3 executam
    CHECK_EQ(m.current().cpus.size(), 3u);
    m.runToEnd();
    CHECK(noViolations(checkInvariants(m.history())));

    // AddTask: mesmas validações do parser; ingresso no passado é recusado.
    // Revisto no B3: até o B2 a tarefa nova era (1, 5), mas com ela o G1 (RM)
    // teria U = 1/4 + 2/6 + 1/5 = 0,7833 > 3(2^(1/3) − 1) = 0,7798 e o teste
    // de escalonabilidade a recusa (D54). Agora a recusa é conferida e a
    // tarefa aceita é (1, 10): U = 0,6833.
    Simulator n = loadSim(G1_TEXT);
    stepTo(n, 3);
    Edit add = makeEdit(EditKind::AddTask);
    add.newTask.id = "3";
    add.newTask.arrival = 3;
    add.newTask.duration = 1;
    add.newTask.period = 5;
    expectRefused(n, add, "U com a tarefa = 0,7833 > teto RM");
    add.newTask.period = 10;
    CHECK(n.applyEdit(add).ok);
    CHECK_EQ(n.current().tasks.size(), 3u);
    CHECK(n.current().tasks[2].state == TaskState::Running);   // ingresso = agora: já executa
    CHECK(!n.current().tasks[2].color.empty());                // cor automática (D17)
    CHECK_EQ(n.current().tasks[2].deadline, 10);               // prazo padrão = período (D8)
    add.newTask.id = "4";
    add.newTask.arrival = 1;
    expectRefused(n, add, "passado");
    add.newTask.arrival = 9;
    add.newTask.color = "XYZ";
    expectRefused(n, add, "Nova tarefa");
    n.runToEnd();
    CHECK(noViolations(checkInvariants(n.history())));
}

// runToEnd: termina, ou para por limite de instantes ou de memória, sem travar.
static void testRunToEnd() {
    Simulator g1 = loadSim(G1_TEXT);
    const RunSummary full = g1.runToEnd();
    CHECK(full.finished);
    CHECK_EQ(full.ticks, g1.current().tick);
    CHECK(full.message.find("concluída") != std::string::npos);

    Simulator longRun = loadSim("RM;2;1\n1;FF0000;0;1;1000000;1000000\n");
    const RunSummary byTicks = longRun.runToEnd(1000);
    CHECK(!byTicks.finished);
    CHECK_EQ(byTicks.ticks, 1000);
    CHECK(byTicks.message.find("limite de 1000 instantes") != std::string::npos);
    CHECK(longRun.stepForward());                             // dá para continuar daqui

    std::string many = "EDF;2;2\n";
    for (int i = 0; i < 2000; ++i) many += "T" + std::to_string(i) + ";;0;1;1000\n";
    Simulator heavy = loadSim(many);
    const RunSummary byMemory = heavy.runToEnd(NO_TICK_LIMIT, std::size_t(20) << 20);  // 20 MB
    CHECK(!byMemory.finished);
    CHECK(byMemory.message.find("20 MB") != std::string::npos);
    CHECK(heavy.history().size() * estimateSnapshotBytes(heavy.current()) < (std::size_t(25) << 20));

    // Tarefa suspensa e nunca retomada: a simulação não termina sozinha.
    // runToEnd para quando nada mais pode mudar, depois de registrar todas as
    // ativações e perdas de prazo dela.
    Simulator stuck = loadSim(G1_TEXT);
    stepTo(stuck, 4);
    CHECK(stuck.applyEdit(makeEdit(EditKind::Suspend, 0)).ok);
    const RunSummary byStall = stuck.runToEnd();
    CHECK(!byStall.finished);
    CHECK(byStall.message.find("suspensas (1)") != std::string::npos);
    CHECK(stalled(stuck.current()));
    CHECK_EQ(stuck.current().tasks[0].released, PERIODIC_ACTIVATION_LIMIT);
    CHECK_EQ(stuck.current().tasks[0].deadlineMisses, PERIODIC_ACTIVATION_LIMIT - 1);  // a 1ª ocorrência terminou em 1
    CHECK(stuck.current().tick < 100);
    CHECK(!stalled(loadSim(G1_TEXT).current()));
    CHECK(noViolations(checkInvariants(stuck.history())));

    // jumpTo com tarefa suspensa: o relógio pode avançar até o instante pedido,
    // mas o histórico respeita o teto de memória em vez de crescer até faltar
    // memória.
    CHECK(stuck.jumpTo(stuck.current().tick + 50).message.empty());
    const RunSummary capped = stuck.jumpTo(2000000000, std::size_t(4) << 20);  // 4 MB
    CHECK(capped.message.find("4 MB") != std::string::npos);
    CHECK(stuck.history().size() * estimateSnapshotBytes(stuck.current()) <= (std::size_t(4) << 20));

    // Sem limite de instantes por padrão [A2.4]: só a memória limita.
    CHECK_EQ(NO_TICK_LIMIT, std::numeric_limits<Tick>::max());
}

// Desempenho: avançar um passo com 100 tarefas leva menos de 16 ms (um quadro
// de tela a 60 Hz), para o passo a passo e o "play" da janela ficarem fluidos
// [A1.5, A5]. Sistema sobrecarregado de propósito (utilização 6 em 4 CPUs): há
// sempre muitas tarefas prontas, o pior caso para o escalonador.
static void testStepSpeed() {
    std::string text = "RM;2;4\n";
    for (int i = 0; i < 100; ++i) text += "T" + std::to_string(i) + ";;0;3;50;50\n";
    Simulator sim = loadSim(text);

    const int steps = 200;
    const auto start = std::chrono::steady_clock::now();
    int done = 0;
    while (done < steps && sim.stepForward()) ++done;
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - start).count();

    CHECK_EQ(done, steps);  // a simulação não acabou antes dos 200 passos
    const double avgMs = done > 0 ? static_cast<double>(micros) / done / 1000.0 : 0.0;
    CHECK(avgMs < 16.0);
    std::cout << "  (passo com 100 tarefas: " << avgMs << " ms em média, " << done << " passos)\n";
}

// Fuzz de edições: sequências aleatórias de avançar/voltar/pular/editar em
// sistemas aleatórios. Toda recusa deixa histórico e cursor intactos; no fim,
// as invariantes valem em todo o histórico e repetir a sequência dá o mesmo
// resultado (determinismo, também depois de edições).
// Com 'projectB' (auditoria do B: RG4, A1.5.2, A3.4): cada sistema ganha um
// servidor de tipo sorteado, uma aperiódica e uma esporádica, e o AddTask
// também cria servidores e esporádicas, para as mesmas garantias valerem com
// os tipos de tarefa do Projeto B.
static void testEditFuzz(int systems, bool projectB = false) {
    uint64_t state = projectB ? 3122026 : 31102026;
    static const char* serverIds[] = {"BS01", "PS01", "DS01", "SS01"};
    int failures = 0;
    int accepted = 0, refused = 0;
    static const char* texts[] = {"RM", "edf", "XYZ", "FF00AA", "#33cc33", "000000", "GG0000"};
    for (int n = 0; n < systems && failures == 0; ++n) {
        const int taskCount = fuzzRange(state, 1, 6);
        std::string text = std::string(fuzzRange(state, 0, 1) ? "EDF" : "RM") + ";2;" +
                           std::to_string(fuzzRange(state, 1, 3)) + "\n";
        for (int i = 0; i < taskCount; ++i) {
            const int period = fuzzRange(state, 2, 12);
            text += "T" + std::to_string(i) + ";;" + std::to_string(fuzzRange(state, 0, 6)) + ";" +
                    std::to_string(fuzzRange(state, 1, period)) + ";" + std::to_string(period) + ";" +
                    std::to_string(fuzzRange(state, 1, 2 * period)) + "\n";
        }
        if (projectB) {
            text += std::string(serverIds[fuzzRange(state, 0, 3)]) + ";;0;" + std::to_string(fuzzRange(state, 1, 3)) +
                    ";" + std::to_string(fuzzRange(state, 4, 10)) + "\n";
            text += "A;;" + std::to_string(fuzzRange(state, 0, 8)) + ";" + std::to_string(fuzzRange(state, 1, 5)) +
                    ";0;" + std::to_string(fuzzRange(state, 0, 9)) + "\n";
            text += "E;;" + std::to_string(fuzzRange(state, 0, 4)) + ";1;-4;" +
                    std::to_string(fuzzRange(state, 0, 4)) + ";0,4,9\n";
        }
        // A mesma sequência é aplicada em dois simuladores (determinismo).
        const uint64_t opsSeed = fuzzNext(state);
        Simulator sims[2] = {loadSim(text), loadSim(text)};
        for (Simulator& sim : sims) {
            uint64_t ops = opsSeed;
            for (int op = 0; op < 40; ++op) {
                const int what = fuzzRange(ops, 0, 9);
                if (what <= 3) {
                    for (int i = fuzzRange(ops, 1, 5); i > 0; --i) sim.stepForward();
                } else if (what == 4) {
                    sim.stepBack();
                } else if (what == 5) {
                    sim.jumpTo(fuzzRange(ops, 0, static_cast<int>(sim.history().size()) + 5));
                } else {
                    Edit e = makeEdit(static_cast<EditKind>(fuzzRange(ops, 0, 15)),
                                      fuzzRange(ops, -1, static_cast<int>(sim.current().tasks.size())),
                                      fuzzRange(ops, -2, 25), texts[fuzzRange(ops, 0, 6)]);
                    e.newTask.id = fuzzRange(ops, 0, 3) == 0 ? "T0" : "N" + std::to_string(op);
                    e.newTask.arrival = sim.current().tick + fuzzRange(ops, -1, 4);
                    e.newTask.duration = fuzzRange(ops, 1, 4);
                    e.newTask.period = fuzzRange(ops, 0, 12);
                    e.newTask.deadline = fuzzRange(ops, 0, 12);
                    const int kind = projectB ? fuzzRange(ops, 0, 2) : 2;
                    if (kind == 0) {         // servidor novo (PSxx, DSxx...)
                        e.newTask.id = std::string(serverIds[fuzzRange(ops, 0, 3)]).substr(0, 2) + std::to_string(op);
                        e.newTask.period = fuzzRange(ops, 3, 12);
                    } else if (kind == 1) {  // esporádica nova
                        e.newTask.period = -fuzzRange(ops, 2, 5);
                        e.newTask.rawEvents = "0,5";
                    }
                    const std::string before = fingerprint(sim);
                    const EditResult r = sim.applyEdit(e);
                    if (r.ok) {
                        ++accepted;
                    } else {
                        ++refused;
                        if (r.message.empty() || fingerprint(sim) != before) {
                            ++failures;
                            std::cerr << "  fuzz de edição: recusa alterou o estado ou veio sem motivo\n" << text;
                        }
                    }
                }
            }
            sim.runToEnd(5000);
            std::vector<std::string> problems = checkInvariants(sim.history());
            if (!problems.empty()) {
                ++failures;
                std::cerr << "  fuzz de edição: sistema " << n << " violou invariantes:\n" << text;
                for (std::size_t k = 0; k < problems.size() && k < 5; ++k) std::cerr << "    " << problems[k] << "\n";
            }
        }
        if (fingerprint(sims[0]) != fingerprint(sims[1])) {
            ++failures;
            std::cerr << "  fuzz de edição: a mesma sequência deu históricos diferentes\n" << text;
        }
    }
    CHECK_EQ(failures, 0);
    CHECK(accepted > 0 && refused > 0);
    std::cout << (projectB ? "  (fuzz de edição B: " : "  (fuzz de edição: ") << systems << " sistemas, " << accepted << " edições aceitas, "
              << refused << " recusadas)\n";
}

// -----------------------------------------------------------------------------
// Etapa B1 — aperiódicas e esporádicas no motor (B1.1–B1.3, D32–D38).
// Regra (resposta do professor no canal da turma, 26/11/2026): sem servidor,
// elas concorrem direto com as periódicas; com servidor, esperam na fila de
// aperiódicas, que só os servidores (Etapa B2) atendem.
// -----------------------------------------------------------------------------

// O que importa ao escalonamento da tarefa i no instante de 's': estado,
// contadores, ocorrências pendentes e eventos do instante. Fica de fora a CPU
// usada (e a migração), porque a afinidade pode mudar a CPU sem mudar quem
// executa quando.
static std::string scheduleView(const SystemSnapshot& s, int i) {
    const Task& t = s.tasks[static_cast<std::size_t>(i)];
    std::ostringstream out;
    out << stateName(t.state) << " run=" << t.runTicks << " rel=" << t.released << " done=" << t.completed
        << " miss=" << t.deadlineMisses << " pre=" << t.preemptions << " jobs=";
    for (const Job& j : t.jobs) out << j.release << "/" << j.absDeadline << "/" << j.remaining << ";";
    out << " occ=";
    for (const Occurrence& o : s.occurrences) {
        if (o.taskIndex == i && o.type != OccurrenceType::Dispatch && o.type != OccurrenceType::Migration) {
            out << occurrenceName(o.type) << ",";
        }
    }
    return out.str();
}

// Não interferência [B1.1]: as tarefas 0..n-1 de 'with' se comportam como em
// 'without' (o mesmo sistema sem as aperiódicas, que vêm depois no arquivo)
// em todos os instantes de 'without'.
static bool sameSchedule(const std::vector<SystemSnapshot>& with,
                         const std::vector<SystemSnapshot>& without, int n) {
    if (with.size() < without.size()) return false;
    for (std::size_t k = 0; k < without.size(); ++k) {
        for (int i = 0; i < n; ++i) {
            if (scheduleView(with[k], i) != scheduleView(without[k], i)) {
                std::cerr << "  interferência no instante " << k << ", tarefa " << without[k].tasks[i].id << ":\n    "
                          << scheduleView(with[k], i) << "\n    " << scheduleView(without[k], i) << "\n";
                return false;
            }
        }
    }
    return true;
}

// Cenários calculados à mão (docs/testes.md, cenários B1-1 a B1-6).
static void testAperiodicEngine() {
    using V = std::vector<Tick>;

    // B1-1 — RM, 1 CPU, aperiódica SEM prazo: sem servidor, ela disputa a CPU
    // (fila de prontos comum) com a menor prioridade (Q-B4, D35). T1 executa
    // [0,2); A em [2,5); T1 chega em 5 e preempta A; A termina em [7,8).
    {
        const std::vector<SystemSnapshot> h = runConfig("RM;2;1\n1;FF0000;0;2;5;5\nA;00FF00;0;4;0\n");
        const int T1 = 0, A = 1;
        CHECK_EQ(gridOf(h, 0, 12), std::string("1 1 A A A 1 1 A - - 1 1"));
        CHECK(occTicks(h, OccurrenceType::Arrival, A) == V({0}));       // chegada no ingresso (Q5)
        CHECK(occTicks(h, OccurrenceType::Preemption, A) == V({5}));
        CHECK(occTicks(h, OccurrenceType::Termination, A) == V({8}));
        CHECK(occTicks(h, OccurrenceType::TaskFinished, A) == V({8}));  // única ocorrência: termina
        CHECK_EQ(countOcc(h, OccurrenceType::Preemption, T1), 0);
        CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, -1), 0);     // sem prazo, nunca perde (D32)
        CHECK(h[0].readyQueue == std::vector<int>({A}));                // fila de prontos comum
        CHECK(h[0].aperiodicQueue.empty());
        CHECK(h[0].tasks[A].jobs.front().absDeadline == NO_DEADLINE);
        CHECK_EQ(h[8].tasks[A].waitTicks, 4);                           // pronta em [0,2) e [5,7)
        CHECK_EQ(h.back().tick, 47);                                    // T1: 10ª ocorrência em [45,47)
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B1-2 — RM, aperiódica COM prazo 2: a chave RM é o prazo (Q-B4), menor
    // que o período 6 de T1, então ela preempta T1 ao chegar em 1.
    {
        const std::vector<SystemSnapshot> h = runConfig("RM;2;1\n1;FF0000;0;3;6;6\nA;00FF00;1;1;0;2\n");
        const int T1 = 0, A = 1;
        CHECK_EQ(gridOf(h, 0, 7), std::string("1 A 1 1 - - 1"));
        CHECK(occTicks(h, OccurrenceType::Preemption, T1) == V({1}));
        CHECK(occTicks(h, OccurrenceType::Termination, A) == V({2}));
        CHECK_EQ(occTicks(h, OccurrenceType::Termination, T1).front(), 4);
        CHECK_EQ(h[1].tasks[A].jobs.front().absDeadline, 3);           // ingresso 1 + prazo 2
        CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, -1), 0);
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B1-3 — EDF, aperiódica sem prazo: chave NO_DEADLINE, atrás de todas.
    {
        const std::vector<SystemSnapshot> h = runConfig("EDF;2;1\n1;FF0000;0;2;4;4\nA;00FF00;0;3;0\n");
        const int A = 1;
        CHECK_EQ(gridOf(h, 0, 10), std::string("1 1 A A 1 1 A - 1 1"));
        CHECK(occTicks(h, OccurrenceType::Preemption, A) == V({4}));
        CHECK(occTicks(h, OccurrenceType::Termination, A) == V({7}));
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B1-4 — esporádica: instantes relativos ao ingresso [B1.3]. Criada em 10
    // com instantes 0, 5 e 12 => prontas em 10, 15 e 22; prazo vazio = |-5| (D33).
    {
        const std::vector<SystemSnapshot> h = runConfig("EDF;2;1\nS;0000FF;10;1;-5;;0,5,12\n");
        CHECK(h[0].tasks[0].state == TaskState::NotArrived);
        CHECK_EQ(h[0].tasks[0].nextRelease, 10);
        CHECK(occTicks(h, OccurrenceType::Arrival, 0) == V({10, 15, 22}));
        CHECK(occTicks(h, OccurrenceType::Termination, 0) == V({11, 16, 23}));
        CHECK(occTicks(h, OccurrenceType::TaskFinished, 0) == V({23}));
        CHECK_EQ(taskOn(h, 9, 0), std::string("-"));
        CHECK_EQ(taskOn(h, 10, 0), std::string("S"));
        CHECK_EQ(taskOn(h, 15, 0), std::string("S"));
        CHECK_EQ(taskOn(h, 22, 0), std::string("S"));
        CHECK(h[12].tasks[0].state == TaskState::Dormant);   // entre ocorrências
        CHECK_EQ(h[15].tasks[0].jobs.front().absDeadline, 20);
        CHECK_EQ(h.back().tick, 23);
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
        // Exemplo literal do enunciado: criada em 10, instante 5 => pronta em 15.
        CHECK(occTicks(runConfig("EDF;2;1\nS;0000FF;10;1;-5;;5\n"), OccurrenceType::Arrival, 0) == V({15}));
    }

    // B1-5 (revisto no B2) — COM servidor: A e E vão para a fila de
    // aperiódicas [B1.1] e o BS01 as executa na CPU livre (R3). Em 2, E (com
    // prazo, absoluto 7) passa à frente de A (sem prazo): EDF para quem tem
    // prazo, FIFO para quem não tem (R6); A continua presa ao BS01 (R5). O
    // BS01 termina em 6, quando não há mais aperiódica para ele (Q-B9).
    {
        Simulator sim = loadSim("RM;2;1\nBS01;FF0000;0;1;4;4\nA;00FF00;1;2;0\nE;0000FF;2;1;-3;5;0,3\n");
        const RunSummary r = sim.runToEnd();
        const std::vector<SystemSnapshot>& h = sim.history();
        const int BS = 0, A = 1, E = 2;
        CHECK(r.finished);
        CHECK_EQ(r.ticks, 6);
        CHECK_EQ(gridOf(h, 0, 7), std::string("- A E A - E -"));
        CHECK_EQ(occNote(h, 1, OccurrenceType::Arrival, A), std::string("fila de aperiódicas"));
        CHECK_EQ(occNote(h, 2, OccurrenceType::Dispatch, E), std::string("servidor BS01"));
        CHECK(occTicks(h, OccurrenceType::Preemption, A) == V({2}));
        CHECK_EQ(h[2].tasks[A].servedBy, BS);                   // presa ao BS01 (R5)
        CHECK(h[2].aperiodicQueue.empty());                     // presa não está na fila global
        CHECK(occTicks(h, OccurrenceType::Termination, E) == V({3, 6}));
        CHECK(occTicks(h, OccurrenceType::Termination, A) == V({4}));
        CHECK(occTicks(h, OccurrenceType::TaskFinished, BS) == V({6}));
        CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, -1), 0);
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B1-6 — 2 CPUs, sem servidor, EDF: as duas aperiódicas sem prazo
    // empatam na chave e o desempate A4.3 decide por ingresso (3): A antes de B.
    {
        const std::vector<SystemSnapshot> h =
            runConfig("EDF;2;2\n1;FF0000;0;2;4;4\nA;00FF00;0;3;0\nB;0000FF;1;1;0\n");
        CHECK_EQ(gridOf(h, 0, 5), std::string("1 1 B - 1"));   // CPU1
        CHECK_EQ(gridOf(h, 1, 5), std::string("A A A - -"));   // CPU2
        CHECK(h[1].readyQueue == std::vector<int>({2}));       // B espera na fila de prontos comum
        CHECK(occTicks(h, OccurrenceType::Termination, 2) == V({3}));
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }
}

// Edição e histórico com aperiódicas/esporádicas (A1.5.2, A3.4, D36).
static void testAperiodicEdits() {
    using V = std::vector<Tick>;
    const int T2 = 1;

    // AddTask de aperiódica no instante 3 do G1 (CPU livre): executa já.
    Simulator n = loadSim(G1_TEXT);
    stepTo(n, 3);
    Edit add = makeEdit(EditKind::AddTask);
    add.newTask.id = "A";
    add.newTask.arrival = 3;
    add.newTask.duration = 1;
    add.newTask.period = 0;
    CHECK(n.applyEdit(add).ok);
    CHECK(n.current().tasks[2].kind == TaskKind::Aperiodic);
    CHECK(n.current().tasks[2].state == TaskState::Running);
    expectRefused(n, makeEdit(EditKind::SetPeriod, 2, 5), "define o tipo");
    n.stepForward();
    CHECK(n.current().tasks[2].state == TaskState::Terminated);

    // AddTask de esporádica no instante 3 do G1: ingresso 5, |período| 6,
    // prazo 2 (chave RM 2, Q-B4), instantes 0 e 9 => prontas em 5 e 14.
    // Revisto no B3: até o B2 era |período| 2 com instantes 0 e 2, mas sem
    // servidor a esporádica entra no teste como C/|periodo| (D50) e 1/2 levaria
    // U a 1,0833 > 0,7798: recusada. Com |período| 6, U = 0,75 <= 0,7798.
    // Grade 3..15: "- 1 S 2 2 1 - - - 1 2 2 S". No RM a esporádica tem a
    // prioridade do intervalo mínimo |periodo| = 6 (D67), a mesma de T2
    // (período 6): em 14, T2 já executava e fica (critério 1 do A4.3); S
    // executa em 15 e cumpre o prazo 16.
    Simulator sp = loadSim(G1_TEXT);
    stepTo(sp, 3);
    Edit s = makeEdit(EditKind::AddTask);
    s.newTask.id = "S";
    s.newTask.arrival = 5;
    s.newTask.duration = 1;
    s.newTask.period = -2;
    s.newTask.rawEvents = "0,2";
    expectRefused(sp, s, "esporádica sem servidor: C/|periodo| = 1/2 = 0,5000");
    s.newTask.period = -6;
    s.newTask.deadline = 2;
    s.newTask.rawEvents = "0,9";
    CHECK(sp.applyEdit(s).ok);
    const int S = 2;
    CHECK(sp.current().tasks[S].kind == TaskKind::Sporadic);
    CHECK_EQ(sp.current().tasks[S].deadline, 2);
    CHECK_EQ(sp.current().tasks[S].nextRelease, 5);
    CHECK(sp.applyEdit(makeEdit(EditKind::SetArrival, S, 4)).ok);  // os instantes acompanham o ingresso
    CHECK_EQ(sp.current().tasks[S].nextRelease, 4);
    CHECK(sp.applyEdit(makeEdit(EditKind::SetArrival, S, 5)).ok);
    CHECK_EQ(sp.current().tasks[S].nextRelease, 5);
    CHECK(sp.runToEnd().finished);
    const std::vector<SystemSnapshot>& h = sp.history();
    std::string grid;
    for (Tick k = 3; k < 16; ++k) grid += (grid.empty() ? "" : " ") + taskOn(h, k, 0);
    CHECK_EQ(grid, std::string("- 1 S 2 2 1 - - - 1 2 2 S"));
    CHECK(occTicks(h, OccurrenceType::Preemption, T2).empty());
    CHECK(occTicks(h, OccurrenceType::Termination, S) == V({6, 16}));
    CHECK(occTicks(h, OccurrenceType::TaskFinished, S) == V({16}));
    CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, -1), 0);
    CHECK(noViolations(checkInvariants(h)));
    CHECK(sp.jumpTo(6).message.empty());                      // S dormente entre as ocorrências
    expectRefused(sp, makeEdit(EditKind::ActivateNow, S), "não podem ser antecipadas");

    // AddTask de esporádica que viola o intervalo mínimo: o parser a deixaria
    // ignorada (D70), então ela não é criada, com o motivo (antes do teste de
    // escalonabilidade).
    Simulator bad = loadSim(G1_TEXT);
    s.newTask.rawEvents = "0,1";
    expectRefused(bad, s, "intervalo mínimo");

    // Aperiódica suspensa e nunca retomada: runToEnd para com o motivo.
    const std::string b11 = "RM;2;1\n1;FF0000;0;2;5;5\nA;00FF00;0;4;0\n";
    Simulator susp = loadSim(b11);
    CHECK(susp.applyEdit(makeEdit(EditKind::Suspend, 1)).ok);
    const RunSummary stop = susp.runToEnd();
    CHECK(!stop.finished);
    CHECK(stop.message.find("suspensas (A)") != std::string::npos);

    // Retroceder/avançar com os campos novos (cópia por valor, invariante 10).
    Simulator nav = loadSim(b11);
    for (int i = 0; i < 20; ++i) nav.stepForward();
    const std::string first = fingerprint(nav);
    for (int i = 0; i < 20; ++i) nav.stepBack();
    for (int i = 0; i < 20; ++i) nav.stepForward();
    CHECK(fingerprint(nav) == first);
    const std::vector<SystemSnapshot> direct = runConfig(b11);
    bool same = true;
    for (std::size_t k = 0; k <= 20; ++k) same = same && serializeSnapshot(nav.history()[k]) == serializeSnapshot(direct[k]);
    CHECK(same);
}

// Fuzz da Etapa B1: sistemas aleatórios com periódicas, aperiódicas e
// esporádicas (instantes válidos), com e sem servidor. Verifica as
// invariantes 1–14 em todo o histórico, que tudo termina com o nº certo de
// ocorrências, que com um BS (revisto no B2) as periódicas não sofrem
// interferência [B1.1], e o determinismo.
static void testAperiodicFuzz(int systems) {
    uint64_t state = 26112026;
    int failures = 0;
    for (int n = 0; n < systems && failures == 0; ++n) {
        const bool withServer = fuzzRange(state, 0, 2) == 0;
        std::string header = std::string(fuzzRange(state, 0, 1) ? "EDF" : "RM") + ";2;" +
                             std::to_string(fuzzRange(state, 1, 3)) + "\n";
        std::string periodic;
        const int periodicCount = fuzzRange(state, 1, 4);
        for (int i = 0; i < periodicCount; ++i) {
            const int period = fuzzRange(state, 2, 15);
            periodic += "T" + std::to_string(i) + ";;" +
                        std::to_string(fuzzRange(state, 0, 8)) + ";" + std::to_string(fuzzRange(state, 1, period)) +
                        ";" + std::to_string(period) + ";" + std::to_string(fuzzRange(state, 1, 2 * period)) + "\n";
        }
        std::string extra;
        for (int i = fuzzRange(state, 1, 4); i > 0; --i) {
            const std::string deadline = fuzzRange(state, 0, 1) ? "0" : std::to_string(fuzzRange(state, 1, 15));
            const std::string arrival = std::to_string(fuzzRange(state, 0, 20));
            const std::string duration = std::to_string(fuzzRange(state, 1, 5));
            if (fuzzRange(state, 0, 1)) {
                extra += "A" + std::to_string(i) + ";;" + arrival + ";" + duration + ";0;" + deadline + "\n";
            } else {
                const int gap = fuzzRange(state, 1, 6);
                std::string offsets;
                Tick at = fuzzRange(state, 0, 10);
                for (int k = fuzzRange(state, 1, 4); k > 0; --k) {
                    offsets += (offsets.empty() ? "" : ",") + std::to_string(at);
                    at += gap + fuzzRange(state, 0, 4);
                }
                extra += "S" + std::to_string(i) + ";;" + arrival + ";" + duration + ";-" + std::to_string(gap) +
                         ";" + deadline + ";" + offsets + "\n";
            }
        }
        // Com servidor (Etapa B2): um BS depois das periódicas; ele só usa CPU
        // que sobra, então as periódicas não podem mudar [B1.1] (R3).
        const std::string text = header + periodic + (withServer ? "BS1;;0;1;5;5\n" : "") + extra;

        Simulator sim = loadSim(text);
        const RunSummary r = sim.runToEnd();
        std::vector<std::string> problems = checkInvariants(sim.history());
        if (!r.finished) problems.push_back("não terminou");
        for (const std::string& p : checkFinalState(sim.history())) problems.push_back(p);
        if (withServer && !sameSchedule(sim.history(), runConfig(header + periodic), periodicCount)) {
            problems.push_back("com BS: as periódicas sofreram interferência");
        }
        if (n % 10 == 0) {
            Simulator again = loadSim(text);
            again.runToEnd();
            if (fingerprint(again) != fingerprint(sim)) problems.push_back("invariante 9: históricos diferentes");
        }
        if (!problems.empty()) {
            ++failures;
            std::cerr << "  fuzz B1: sistema " << n << " falhou:\n" << text;
            for (std::size_t k = 0; k < problems.size() && k < 5; ++k) std::cerr << "    " << problems[k] << "\n";
        }
    }
    CHECK_EQ(failures, 0);
    std::cout << "  (fuzz B1: " << systems << " sistemas com aperiódicas/esporádicas)\n";
}

// -----------------------------------------------------------------------------
// Etapa B2 — servidores BS, PS, DS e SS [B2, B2.1, B2.2] (docs/testes.md §7c)
// -----------------------------------------------------------------------------

// Capacidade restante do servidor 'i' no instante k (depois de processá-lo).
static Tick budgetAt(const std::vector<SystemSnapshot>& h, Tick k, int i) {
    return h[static_cast<std::size_t>(k)].tasks[static_cast<std::size_t>(i)].serverBudget;
}

// Reposições pendentes do SS 'i' no instante k, como "(29,2)(36,2)".
static std::string replenishmentsAt(const std::vector<SystemSnapshot>& h, Tick k, int i) {
    std::string out;
    for (const Replenishment& r : h[static_cast<std::size_t>(k)].tasks[static_cast<std::size_t>(i)].ssReplenishments) {
        out += "(" + std::to_string(r.at) + "," + std::to_string(r.amount) + ")";
    }
    return out;
}

// Exemplo do professor (canal da turma, 26/11/2026): SS com capacidade 5 e
// período 10, 2 CPUs, duas aperiódicas de duração 3 chegando em 5.
static const std::string PROF_SS_TEXT = "RM;1;2\nSS01;808000;0;5;10;10\nA1;FF0000;5;3;0\nA2;0000FF;5;3;0\n";

// Cenários calculados à mão: versões x2 dos exemplos do capítulo (§2.8.1,
// docs/projeto-b-teoria.md) e o exemplo do professor.
static void testServerEngine() {
    using V = std::vector<Tick>;

    // B2-1 — BS (Fig. 2.14): A(4,10) e B(8,20) pelo RM; C chega em 5 e D em
    // 12, duração 1. O BS só usa a CPU quando nenhuma periódica a quer (R3):
    // C e D executam no fim, em 16 e 17. As periódicas não mudam [B1.1].
    {
        const std::string periodic = "RM;2;1\nA;FF0000;0;4;10;10\nB;0000FF;0;8;20;20\n";
        const std::vector<SystemSnapshot> h =
            runConfig(periodic + "C;00AA00;5;1;0\nD;AA00AA;12;1;0\nBS01;808000;0;1;100;100\n");
        const int C = 2, D = 3, BS = 4;
        CHECK_EQ(gridOf(h, 0, 20), std::string("A A A A B B B B B B A A A A B B C D - -"));
        CHECK(occTicks(h, OccurrenceType::Termination, C) == V({17}));   // resposta 12
        CHECK(occTicks(h, OccurrenceType::Termination, D) == V({18}));   // resposta 6
        CHECK_EQ(h[16].tasks[C].servedBy, BS);
        CHECK(h[16].tasks[BS].state == TaskState::Running);
        CHECK(h[12].aperiodicQueue == std::vector<int>({C, D}));         // FIFO (R6)
        CHECK(occTicks(h, OccurrenceType::TaskFinished, BS) == V({18})); // nada mais a atender (Q-B9)
        CHECK_EQ(budgetAt(h, 16, BS), 0);                                // BS não tem capacidade
        CHECK(sameSchedule(h, runConfig(periodic), 2));
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-2 — PS (Fig. 2.15 x2): PS(C=2, T=10) > A(8,20) > B(16,40); C chega em
    // 10 (dur. 2), D em 24 (dur. 1). Em 0 e 20 não há aperiódica: o PS perde a
    // capacidade. D chega com capacidade 0 e espera a ativação de 30. Em 31 a
    // fila esvazia e a sobra (1) é perdida.
    {
        const std::vector<SystemSnapshot> h = runConfig(
            "RM;2;1\nPS01;808000;0;2;10;10\nA;FF0000;0;8;20;20\nB;0000FF;0;16;40;40\nC;00AA00;10;2;0\nD;AA00AA;24;1;0\n");
        const int PS = 0, B = 2, C = 3, D = 4;
        CHECK_EQ(gridOf(h, 0, 40),
                 std::string("A A A A A A A A B B C C B B B B B B B B A A A A A A A A B B D B B B B - - - - -"));
        CHECK_EQ(budgetAt(h, 0, PS), 0);                     // ativação sem pedido: perde tudo
        CHECK(h[0].tasks[PS].state == TaskState::Dormant);
        CHECK_EQ(budgetAt(h, 10, PS), 2);
        CHECK_EQ(budgetAt(h, 11, PS), 1);
        CHECK_EQ(budgetAt(h, 12, PS), 0);
        CHECK_EQ(budgetAt(h, 24, PS), 0);
        CHECK(h[24].aperiodicQueue == std::vector<int>({D}));  // D espera a próxima ativação
        CHECK_EQ(h[24].tasks[D].servedBy, -1);
        CHECK_EQ(budgetAt(h, 30, PS), 2);
        CHECK_EQ(budgetAt(h, 31, PS), 0);                    // fila vazia no meio do período: perde 1
        CHECK_EQ(h[30].tasks[D].servedBy, PS);
        // B perde a CPU para o PS (C em 10, D em 30) e para A (20).
        const V preemptB = occTicks(h, OccurrenceType::Preemption, B);
        CHECK(preemptB.size() >= 3 && V(preemptB.begin(), preemptB.begin() + 3) == V({10, 20, 30}));
        CHECK(occTicks(h, OccurrenceType::Termination, C) == V({12}));
        CHECK(occTicks(h, OccurrenceType::Termination, D) == V({31}));  // resposta 7
        const V arrivalsPs = occTicks(h, OccurrenceType::Arrival, PS);  // reposição a cada ativação
        CHECK(arrivalsPs.size() >= 4 && V(arrivalsPs.begin(), arrivalsPs.begin() + 4) == V({0, 10, 20, 30}));
        CHECK_EQ(countOcc(h, OccurrenceType::DeadlineMiss, PS), 0);  // servidor não "perde prazo" (D46)
        CHECK(occTicks(h, OccurrenceType::TaskFinished, PS) == V({100}));  // 10 ativações e nada pendente
        // Eventos de capacidade (D65): esgotada em 12 por C; em 31 a sobra é
        // perdida por falta de pedido, o que não é esgotamento; o PS repõe na
        // ativação (ícone de chegada), sem ícone de reposição.
        CHECK(occTicks(h, OccurrenceType::BudgetExhausted, PS) == V({12}));
        CHECK_EQ(occNote(h, 12, OccurrenceType::BudgetExhausted, PS), std::string("capacidade 0 de 2"));
        CHECK(occTicks(h, OccurrenceType::BudgetReplenished, PS).empty());
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-3 — DS (Fig. 2.16 x2): mesmo sistema com DS. Sem aperiódica em 0, a
    // capacidade é preservada; D chega em 24 e é atendida na hora,
    // preemptando A (resposta 1, contra 7 no PS). Em 30 a capacidade volta ao
    // máximo 2, sem acumular (1 + 2 = 3 seria errado).
    {
        const std::vector<SystemSnapshot> h = runConfig(
            "RM;2;1\nDS01;808000;0;2;10;10\nA;FF0000;0;8;20;20\nB;0000FF;0;16;40;40\nC;00AA00;10;2;0\nD;AA00AA;24;1;0\n");
        const int DS = 0, A = 1, D = 4;
        CHECK_EQ(gridOf(h, 0, 40),
                 std::string("A A A A A A A A B B C C B B B B B B B B A A A A D A A A A B B B B B B - - - - -"));
        CHECK_EQ(budgetAt(h, 0, DS), 2);                     // preservada
        CHECK_EQ(budgetAt(h, 9, DS), 2);
        CHECK_EQ(budgetAt(h, 11, DS), 1);
        CHECK_EQ(budgetAt(h, 12, DS), 0);
        CHECK_EQ(budgetAt(h, 20, DS), 2);
        CHECK_EQ(budgetAt(h, 25, DS), 1);
        CHECK_EQ(budgetAt(h, 29, DS), 1);
        CHECK_EQ(budgetAt(h, 30, DS), 2);                    // volta ao máximo, sem acumular
        CHECK(occTicks(h, OccurrenceType::Preemption, A) == V({24}));
        CHECK(occTicks(h, OccurrenceType::Termination, D) == V({25}));
        CHECK_EQ(countOccIn(h, OccurrenceType::DeadlineMiss, -1, 0, 40), 0);
        CHECK(occTicks(h, OccurrenceType::BudgetExhausted, DS) == V({12}));  // D65
        CHECK(occTicks(h, OccurrenceType::BudgetReplenished, DS).empty());   // repõe na ativação
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-4 — SS (Fig. 2.17 x2): A(2,10) > SS(C=5, T=20) > B(12,28); C chega em
    // 9 (dur. 2), D em 16 (dur. 2). O intervalo ativo começa em 9 (pedido e
    // capacidade, R9) e não fecha quando A preempta C em 10; fecha em 13
    // (fila vazia) e agenda +2 em 9 + 20 = 29. D: intervalo [16, 18) e +2 em 36.
    {
        const std::vector<SystemSnapshot> h = runConfig(
            "RM;2;1\nA;FF0000;0;2;10;10\nSS01;808000;0;5;20;20\nB;0000FF;0;12;28;28\nC;00AA00;9;2;0\nD;AA00AA;16;2;0\n");
        const int SS = 1, C = 3, D = 4;
        CHECK_EQ(gridOf(h, 0, 28), std::string("A A B B B B B B B C A A C B B B D D B B A A - - - - - -"));
        CHECK_EQ(budgetAt(h, 9, SS), 5);
        CHECK_EQ(budgetAt(h, 10, SS), 4);
        CHECK_EQ(budgetAt(h, 13, SS), 3);
        CHECK_EQ(budgetAt(h, 18, SS), 1);
        CHECK_EQ(budgetAt(h, 28, SS), 1);
        CHECK_EQ(budgetAt(h, 29, SS), 3);                    // reposição de C no instante certo
        CHECK_EQ(budgetAt(h, 35, SS), 3);
        CHECK_EQ(budgetAt(h, 36, SS), 5);                    // reposição de D
        CHECK_EQ(h[8].tasks[SS].ssIntervalStart, -1);        // A executou em 0 sem pedido: nada agendado
        CHECK_EQ(h[10].tasks[SS].ssIntervalStart, 9);        // a preempção por A não fecha o intervalo
        CHECK_EQ(h[13].tasks[SS].ssIntervalStart, -1);
        CHECK_EQ(replenishmentsAt(h, 13, SS), std::string("(29,2)"));
        CHECK_EQ(replenishmentsAt(h, 18, SS), std::string("(29,2)(36,2)"));
        CHECK_EQ(replenishmentsAt(h, 36, SS), std::string(""));
        CHECK(occTicks(h, OccurrenceType::Preemption, C) == V({10}));
        CHECK(occTicks(h, OccurrenceType::Termination, C) == V({13}));   // resposta 4
        CHECK(occTicks(h, OccurrenceType::Termination, D) == V({18}));   // resposta 2
        // Reposições fora da ativação (20, 40...) com ícone próprio (D65); a
        // capacidade nunca chega a 0.
        CHECK(occTicks(h, OccurrenceType::BudgetReplenished, SS) == V({29, 36}));
        CHECK_EQ(occNote(h, 29, OccurrenceType::BudgetReplenished, SS), std::string("+2: capacidade 3 de 5"));
        CHECK(occTicks(h, OccurrenceType::BudgetExhausted, SS).empty());
        CHECK_EQ(countOccIn(h, OccurrenceType::DeadlineMiss, -1, 0, 40), 0);
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-5 — exemplo do professor (R7–R9): as duas aperiódicas executam em
    // paralelo em 5 e 6 (consumo 4); em 7 a capacidade (1) só dá para uma, A1
    // (FIFO), que termina em 8; A2 fica presa ao SS (R5) e espera a reposição
    // de 15 (início do intervalo 5 + 10), quando termina, em 16.
    {
        const std::vector<SystemSnapshot> h = runConfig(PROF_SS_TEXT);
        const int SS = 0, A1 = 1, A2 = 2;
        CHECK_EQ(taskOn(h, 5, 0) + taskOn(h, 5, 1), std::string("A1A2"));
        CHECK_EQ(taskOn(h, 6, 0) + taskOn(h, 6, 1), std::string("A1A2"));
        CHECK_EQ(taskOn(h, 7, 0) + taskOn(h, 7, 1), std::string("A1-"));
        CHECK_EQ(gridOf(h, 0, 16), std::string("- - - - - A1 A1 A1 - - - - - - - -"));
        CHECK_EQ(gridOf(h, 1, 17), std::string("- - - - - A2 A2 - - - - - - - - A2 -"));
        CHECK_EQ(budgetAt(h, 5, SS), 5);
        CHECK_EQ(budgetAt(h, 6, SS), 3);
        CHECK_EQ(budgetAt(h, 7, SS), 1);
        CHECK_EQ(budgetAt(h, 8, SS), 0);
        CHECK_EQ(budgetAt(h, 14, SS), 0);
        CHECK_EQ(budgetAt(h, 15, SS), 5);
        CHECK_EQ(budgetAt(h, 16, SS), 4);
        CHECK_EQ(budgetAt(h, 25, SS), 5);
        CHECK_EQ(h[5].tasks[SS].ssIntervalStart, 5);
        CHECK_EQ(h[8].tasks[SS].ssIntervalStart, -1);        // fecha: capacidade acabou
        CHECK_EQ(replenishmentsAt(h, 8, SS), std::string("(15,5)"));
        CHECK_EQ(replenishmentsAt(h, 16, SS), std::string("(25,1)"));
        CHECK(occTicks(h, OccurrenceType::Preemption, A2) == V({7}));
        CHECK_EQ(occNote(h, 7, OccurrenceType::Preemption, A2), std::string("espera o servidor SS01"));
        CHECK_EQ(h[10].tasks[A2].servedBy, SS);              // presa ao SS durante a espera (R5)
        CHECK(h[10].tasks[A2].state == TaskState::Ready);
        CHECK(h[10].tasks[SS].state == TaskState::Dormant);  // sem capacidade: não disputa CPU
        CHECK(occTicks(h, OccurrenceType::Termination, A1) == V({8}));
        CHECK(occTicks(h, OccurrenceType::Termination, A2) == V({16}));
        // Os dois eventos que o professor descreve (D65): a capacidade se
        // esgota (em 8, depois do último tick consumido) e volta inteira em 15.
        CHECK(occTicks(h, OccurrenceType::BudgetExhausted, SS) == V({8}));
        CHECK(occTicks(h, OccurrenceType::BudgetReplenished, SS) == V({15, 25}));
        CHECK_EQ(occNote(h, 15, OccurrenceType::BudgetReplenished, SS), std::string("+5: capacidade 5 de 5"));
        CHECK_EQ(h.back().tick, 100);                        // SS: 10 ativações e nada pendente (Q-B9)
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-6 — retirada exclusiva com 2 servidores [B2.2] (D41): DS01 (C=1,
    // T=10) é mais prioritário e retira A; DS02 (C=3, T=20) retira B. Em 1 o
    // DS01 fica sem capacidade e A continua presa a ele (R5): mesmo com o
    // DS02 ocioso e com capacidade 1 a partir de 2, A só volta em 10.
    {
        const std::vector<SystemSnapshot> h =
            runConfig("RM;1;2\nDS01;808000;0;1;10;10\nDS02;008080;0;3;20;20\nA;FF0000;0;2;0\nB;0000FF;0;2;0\n");
        const int DS1 = 0, DS2 = 1, A = 2, B = 3;
        CHECK_EQ(h[0].tasks[A].servedBy, DS1);
        CHECK_EQ(h[0].tasks[B].servedBy, DS2);
        CHECK(occTicks(h, OccurrenceType::Preemption, A) == V({1}));
        CHECK(occTicks(h, OccurrenceType::Termination, B) == V({2}));
        CHECK_EQ(budgetAt(h, 5, DS2), 1);
        CHECK(h[5].tasks[DS2].state == TaskState::Dormant);
        CHECK_EQ(h[5].tasks[A].servedBy, DS1);
        CHECK(h[5].aperiodicQueue.empty());
        CHECK_EQ(taskOn(h, 5, 0) + taskOn(h, 5, 1), std::string("--"));
        CHECK(occTicks(h, OccurrenceType::Termination, A) == V({11}));
        bool onlyDs1 = true;  // A nunca executou pelo DS02
        for (const SystemSnapshot& s : h) {
            if (s.tasks[A].state == TaskState::Running && s.tasks[A].servedBy != DS1) onlyDs1 = false;
        }
        CHECK(onlyDs1);
        CHECK(noViolations(checkInvariants(h)));
        CHECK(noViolations(checkFinalState(h)));
    }

    // B2-7 — servidor no EDF é tarefa periódica comum (R4): prazo absoluto =
    // ativação + prazo. DS01 com prazo 3 passa à frente de T1 (prazo 5) no
    // EDF; no RM vale o período (10 > 5) e T1 vem antes.
    {
        const std::string tasks = "T1;FF0000;0;2;5;5\nDS01;808000;0;1;10;3\nA;00AA00;0;1;0\n";
        CHECK_EQ(gridOf(runConfig("EDF;1;1\n" + tasks), 0, 4), std::string("A T1 T1 -"));
        CHECK_EQ(gridOf(runConfig("RM;1;1\n" + tasks), 0, 4), std::string("T1 T1 A -"));
        CHECK_EQ(runConfig("EDF;1;1\n" + tasks)[0].tasks[1].jobs.front().absDeadline, 3);
    }
}

// Etapa B4 — estilo de cada célula do Gantt (ganttCellOf, D59–D61, D63). O
// desenho em si (QPainter) não é testado aqui; esta é a regra que decide qual
// desenho cada tarefa recebe em cada instante.
static void testGanttCells() {
    // Exemplo do professor (B2-5): SS01 atende A1 e A2 em 2 CPUs em 5 e 6.
    {
        const std::vector<SystemSnapshot> h = runConfig(PROF_SS_TEXT);
        const int SS = 0, A1 = 1, A2 = 2;
        CHECK(ganttCellOf(h[5].tasks[SS]) == GanttCell::ServerRunning);     // servidor: hachura
        CHECK(ganttCellOf(h[5].tasks[A1]) == GanttCell::AperiodicRunning);  // aperiódica: borda tracejada
        CHECK(ganttCellOf(h[5].tasks[A2]) == GanttCell::AperiodicRunning);
        CHECK(ganttCellOf(h[10].tasks[A2]) == GanttCell::Ready);  // presa ao SS sem capacidade: pronta, como no A
        CHECK(ganttCellOf(h[10].tasks[SS]) == GanttCell::None);   // servidor dormente: nada
        CHECK(ganttCellOf(h[0].tasks[A1]) == GanttCell::None);    // ainda não chegou
        // Coerência com o painel de CPUs: em todo instante, servidor
        // "executando" tem pelo menos uma CPU com aperiódica atendida por ele
        // (D39), e aperiódica "executando" ocupa uma CPU.
        bool coherent = true;
        for (const SystemSnapshot& s : h) {
            for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
                bool onCpuForServer = false, onCpu = false;
                for (const CPU& c : s.cpus) {
                    if (c.taskIndex == i) onCpu = true;
                    if (c.taskIndex >= 0 && s.tasks[c.taskIndex].servedBy == i) onCpuForServer = true;
                }
                const GanttCell cell = ganttCellOf(s.tasks[i]);
                if (cell == GanttCell::ServerRunning && !onCpuForServer) coherent = false;
                if (cell == GanttCell::AperiodicRunning && !onCpu) coherent = false;
            }
        }
        CHECK(coherent);
    }
    // PS (B2-2): em 10 o PS atende C; a periódica B perdeu a CPU (pronta) e,
    // em 0, A executa como periódica comum (cor sólida, igual ao A).
    {
        const std::vector<SystemSnapshot> h = runConfig(
            "RM;2;1\nPS01;808000;0;2;10;10\nA;FF0000;0;8;20;20\nB;0000FF;0;16;40;40\nC;00AA00;10;2;0\nD;AA00AA;24;1;0\n");
        const int PS = 0, A = 1, B = 2, C = 3;
        CHECK(ganttCellOf(h[0].tasks[A]) == GanttCell::Running);
        CHECK(ganttCellOf(h[0].tasks[PS]) == GanttCell::None);  // sem pedido: dormente
        CHECK(ganttCellOf(h[10].tasks[PS]) == GanttCell::ServerRunning);
        CHECK(ganttCellOf(h[10].tasks[C]) == GanttCell::AperiodicRunning);
        CHECK(ganttCellOf(h[10].tasks[B]) == GanttCell::Ready);
    }
    // Sem servidor (B1-1): a aperiódica concorre direto (R1) e mesmo assim tem
    // o estilo de aperiódica ao executar (D60); a periódica continua sólida.
    {
        const std::vector<SystemSnapshot> h = runConfig("RM;2;1\n1;FF0000;0;2;5;5\nA;00FF00;0;4;0\n");
        const int T1 = 0, A = 1;
        CHECK(ganttCellOf(h[0].tasks[T1]) == GanttCell::Running);
        CHECK(ganttCellOf(h[0].tasks[A]) == GanttCell::Ready);
        CHECK(ganttCellOf(h[2].tasks[A]) == GanttCell::AperiodicRunning);
        CHECK(ganttCellOf(h[2].tasks[T1]) == GanttCell::None);  // dormente até 5
    }
    // Suspensa e terminada valem para qualquer tipo (D61): o estado do A decide.
    {
        Task t;
        t.kind = TaskKind::Aperiodic;
        t.state = TaskState::Suspended;
        CHECK(ganttCellOf(t) == GanttCell::Suspended);
        t.state = TaskState::Terminated;
        CHECK(ganttCellOf(t) == GanttCell::None);
        t.kind = TaskKind::Periodic;
        t.server = ServerType::DS;
        t.state = TaskState::Suspended;
        CHECK(ganttCellOf(t) == GanttCell::Suspended);
        t.state = TaskState::Ready;
        CHECK(ganttCellOf(t) == GanttCell::Ready);
    }
}

// Edição e histórico com servidores (A1.5.2, A3.4, D48).
static void testServerEdits() {
    // Edições sem sentido para servidor: recusadas com o motivo.
    Simulator prof = loadSim(PROF_SS_TEXT);
    stepTo(prof, 8);
    expectRefused(prof, makeEdit(EditKind::SetRemaining, 0, 1), "não tem tempo de execução");
    expectRefused(prof, makeEdit(EditKind::ActivateNow, 0), "repõe a capacidade");
    Simulator bs = loadSim("RM;2;1\nA;FF0000;0;4;10;10\nC;00AA00;5;1;0\nBS01;808000;0;1;100;100\n");
    expectRefused(bs, makeEdit(EditKind::SetPeriod, 2, 7), "Background Server");
    expectRefused(bs, makeEdit(EditKind::SetDuration, 2, 7), "Background Server");

    // Capacidade nunca acima do novo C: duração 2 no instante 5 do exemplo do professor.
    Simulator cap = loadSim(PROF_SS_TEXT);
    stepTo(cap, 5);
    CHECK(cap.applyEdit(makeEdit(EditKind::SetDuration, 0, 2)).ok);
    CHECK_EQ(cap.current().tasks[0].serverBudget, 2);
    CHECK(cap.runToEnd().finished);
    CHECK(noViolations(checkInvariants(cap.history())));

    // Remover o único servidor com A2 presa a ele (R2): A2 fica livre e passa
    // a concorrer direto pela CPU; termina em 11.
    Simulator rem = loadSim(PROF_SS_TEXT);
    stepTo(rem, 10);
    CHECK(rem.applyEdit(makeEdit(EditKind::Remove, 0)).ok);
    CHECK_EQ(rem.current().tasks[2].servedBy, -1);
    CHECK(rem.current().tasks[2].state == TaskState::Running);
    CHECK(rem.runToEnd().finished);
    CHECK(occTicks(rem.history(), OccurrenceType::Termination, 2) == std::vector<Tick>({11}));
    CHECK(noViolations(checkInvariants(rem.history())));

    // AddTask de servidor durante a simulação: a aperiódica que concorria
    // direto passa a ser atendida por ele, no mesmo instante.
    Simulator add = loadSim("RM;2;1\n1;FF0000;0;1;4;4\nA;00AA00;0;6;0\n");
    stepTo(add, 2);
    Edit ps = makeEdit(EditKind::AddTask);
    ps.newTask.id = "PS01";
    ps.newTask.arrival = 2;
    ps.newTask.duration = 1;
    ps.newTask.period = 4;
    CHECK(add.applyEdit(ps).ok);
    CHECK(add.current().tasks[2].server == ServerType::PS);
    CHECK_EQ(add.current().tasks[1].servedBy, 2);
    CHECK(add.runToEnd().finished);
    CHECK(noViolations(checkInvariants(add.history())));
    CHECK(noViolations(checkFinalState(add.history())));

    // Servidor suspenso com aperiódica presa: runToEnd para com o motivo,
    // depois das 10 ativações dele (D48).
    Simulator susp = loadSim(PROF_SS_TEXT);
    stepTo(susp, 8);
    CHECK(susp.applyEdit(makeEdit(EditKind::Suspend, 0)).ok);
    const RunSummary stop = susp.runToEnd();
    CHECK(!stop.finished);
    CHECK(stalled(susp.current()));
    CHECK(stop.message.find("suspensas (SS01)") != std::string::npos);
    CHECK(stop.message.find("A2") != std::string::npos);
    CHECK(noViolations(checkInvariants(susp.history())));

    // Retroceder/avançar com os campos novos (cópia por valor, invariante 10).
    Simulator nav = loadSim(PROF_SS_TEXT);
    for (int i = 0; i < 20; ++i) nav.stepForward();
    const std::string first = fingerprint(nav);
    for (int i = 0; i < 20; ++i) nav.stepBack();
    for (int i = 0; i < 20; ++i) nav.stepForward();
    CHECK(fingerprint(nav) == first);
    const std::vector<SystemSnapshot> direct = runConfig(PROF_SS_TEXT);
    bool same = true;
    for (std::size_t k = 0; k <= 20; ++k) same = same && serializeSnapshot(nav.history()[k]) == serializeSnapshot(direct[k]);
    CHECK(same);
}

// Fuzz da Etapa B2: sistemas aleatórios com periódicas, 1 a 3 servidores de
// tipos sorteados e aperiódicas/esporádicas. Verifica as invariantes 1–14
// (capacidade nunca negativa nem acima de C, aperiódica nunca em duas CPUs,
// só executa dentro de servidor), que tudo termina (nada trava), a
// conservação da capacidade do SS (restante + reposições agendadas +
// consumo do intervalo aberto = C), a não interferência quando só há BS e o
// determinismo.
static void testServerFuzz(int systems) {
    uint64_t state = 2122026;
    int failures = 0;
    static const char* const prefixes[] = {"BS", "PS", "DS", "SS"};
    for (int n = 0; n < systems && failures == 0; ++n) {
        std::string header = std::string(fuzzRange(state, 0, 1) ? "EDF" : "RM") + ";2;" +
                             std::to_string(fuzzRange(state, 1, 3)) + "\n";
        std::string periodic;
        const int periodicCount = fuzzRange(state, 0, 3);
        for (int i = 0; i < periodicCount; ++i) {
            const int period = fuzzRange(state, 3, 15);
            periodic += "T" + std::to_string(i) + ";;" + std::to_string(fuzzRange(state, 0, 5)) + ";" +
                        std::to_string(fuzzRange(state, 1, period / 2 + 1)) + ";" + std::to_string(period) + "\n";
        }
        std::string servers;
        bool onlyBs = true;
        for (int i = fuzzRange(state, 1, 3); i > 0; --i) {
            const int type = fuzzRange(state, 0, 3);
            onlyBs = onlyBs && type == 0;
            const int capacity = fuzzRange(state, 1, 4);
            const int period = fuzzRange(state, capacity, 12);
            servers += std::string(prefixes[type]) + std::to_string(i) + ";;" + std::to_string(fuzzRange(state, 0, 5)) +
                       ";" + std::to_string(capacity) + ";" + std::to_string(period) + ";" +
                       std::to_string(fuzzRange(state, 1, period)) + "\n";
        }
        std::string extra;
        for (int i = fuzzRange(state, 1, 5); i > 0; --i) {
            const std::string deadline = fuzzRange(state, 0, 1) ? "0" : std::to_string(fuzzRange(state, 1, 15));
            const std::string arrival = std::to_string(fuzzRange(state, 0, 25));
            const std::string duration = std::to_string(fuzzRange(state, 1, 6));
            if (fuzzRange(state, 0, 1)) {
                extra += "A" + std::to_string(i) + ";;" + arrival + ";" + duration + ";0;" + deadline + "\n";
            } else {
                const int gap = fuzzRange(state, 1, 6);
                std::string offsets;
                Tick at = fuzzRange(state, 0, 10);
                for (int k = fuzzRange(state, 1, 3); k > 0; --k) {
                    offsets += (offsets.empty() ? "" : ",") + std::to_string(at);
                    at += gap + fuzzRange(state, 0, 4);
                }
                extra += "S" + std::to_string(i) + ";;" + arrival + ";" + duration + ";-" + std::to_string(gap) +
                         ";" + deadline + ";" + offsets + "\n";
            }
        }
        const std::string text = header + periodic + servers + extra;

        Simulator sim = loadSim(text);
        const RunSummary r = sim.runToEnd(100000);
        std::vector<std::string> problems = checkInvariants(sim.history());
        if (!r.finished) problems.push_back("não terminou: " + r.message);
        for (const std::string& p : checkFinalState(sim.history())) problems.push_back(p);
        for (const SystemSnapshot& s : sim.history()) {
            for (const Task& t : s.tasks) {
                if (t.server != ServerType::SS || t.state == TaskState::Terminated) continue;
                Tick total = t.serverBudget + t.ssConsumed;
                for (const Replenishment& rep : t.ssReplenishments) total += rep.amount;
                if (total != t.duration) {
                    problems.push_back("instante " + std::to_string(s.tick) + ": capacidade do " + t.id + " não se conserva");
                }
            }
        }
        if (onlyBs && periodicCount > 0 && !sameSchedule(sim.history(), runConfig(header + periodic), periodicCount)) {
            problems.push_back("só BS: as periódicas sofreram interferência");
        }
        if (n % 10 == 0) {
            Simulator again = loadSim(text);
            again.runToEnd(100000);
            if (fingerprint(again) != fingerprint(sim)) problems.push_back("invariante 9: históricos diferentes");
        }
        if (!problems.empty()) {
            ++failures;
            std::cerr << "  fuzz B2: sistema " << n << " falhou:\n" << text;
            for (std::size_t k = 0; k < problems.size() && k < 5; ++k) std::cerr << "    " << problems[k] << "\n";
        }
    }
    CHECK_EQ(failures, 0);
    std::cout << "  (fuzz B2: " << systems << " sistemas com servidores)\n";
}

// -----------------------------------------------------------------------------
// Etapa B3 — teste de escalonabilidade (docs/testes.md §7d)
// -----------------------------------------------------------------------------

// Exemplo EDF enviado pelo professor (respostas-professor-b.md): com 1 CPU,
// U(t01..t04) = 0,8605 e com t05 U = 1,0184 > 1.
static const std::string PROF_EDF_TASKS =
    "t01;0000FF;0;12;35;35;\nt02;00FF00;0;09;45;45;\nt03;FF0000;0;13;65;65;\n"
    "t04;000055;0;10;85;85;\nt05;005500;0;15;95;95;\n";

// Dois doubles iguais a menos de 'tol' (as contas do teste são em double).
static bool near(double a, double b, double tol = 1e-4) { return std::fabs(a - b) < tol; }

// Tarefa mínima para os testes diretos de Utilization/admit.
static Task makeTask(const std::string& id, Tick duration, Tick period) {
    Task t;
    t.id = id;
    t.duration = duration;
    t.period = period;
    t.kind = period > 0 ? TaskKind::Periodic : (period == 0 ? TaskKind::Aperiodic : TaskKind::Sporadic);
    if (period > 0) t.server = serverTypeFromId(id);
    return t;
}

// Teste de escalonabilidade na carga do arquivo e nas funções puras [B3]
// (D49–D58). Números calculados à mão em docs/testes.md §7d.
static void testAdmission() {
    // Teto (R10): EDF = m; RM = m·n(2^(1/n) − 1); outro algoritmo = m (D53).
    CHECK(near(utilizationCeiling("EDF", 1, 5), 1.0));
    CHECK(near(utilizationCeiling("EDF", 3, 5), 3.0));
    CHECK(near(utilizationCeiling("RM", 1, 1), 1.0));
    CHECK(near(utilizationCeiling("RM", 1, 2), 0.8284));
    CHECK(near(utilizationCeiling("RM", 1, 3), 0.7798));
    CHECK(near(utilizationCeiling("RM", 2, 2), 1.6569));
    CHECK(near(utilizationCeiling("FIFO", 2, 7), 2.0));

    // B3-1: exemplo do professor, EDF, 1 CPU: t01..t04 aceitas, t05 recusada.
    // O arquivo carrega (A3.3.7) e t05 fica fora da simulação, com o motivo.
    const ParseResult one = parse("EDF;2;1\n" + PROF_EDF_TASKS);
    CHECK(one.ok());
    CHECK_EQ(one.config.tasks.size(), 5u);
    for (int i = 0; i < 4; ++i) CHECK(!one.config.tasks[i].ignored);
    CHECK(one.config.tasks[4].ignored);
    CHECK(one.config.tasks[4].ignoredReason.find("recusada") != std::string::npos);
    CHECK(hasMessage(one.warnings, {"Linha 6", "'t05' foi recusada", "U antes = 0,8605",
                                    "U com a tarefa = 1,0184 > teto EDF = m = 1", "n = 5",
                                    "C/T = 15/95 = 0,1579", "fora da simulação"}));
    CHECK(!hasMessage(one.warnings, {"'t04' foi recusada"}));
    CHECK(near(systemUtilization(one.config.tasks).total(), 0.8605));
    // A simulação roda só com as aceitas: t05 nunca executa nem perde prazo.
    const std::vector<SystemSnapshot> h1 = runConfigParsed(one.config);
    CHECK(finished(h1.back()));
    CHECK_EQ(countOcc(h1, OccurrenceType::Arrival, 4), 0);
    CHECK_EQ(countOcc(h1, OccurrenceType::DeadlineMiss, -1), 0);
    CHECK(noViolations(checkInvariants(h1)));

    // B3-2: o mesmo arquivo com 2 CPUs: teto 2, U = 1,0184 => todas aceitas.
    const ParseResult two = parse("EDF;2;2\n" + PROF_EDF_TASKS);
    CHECK(two.ok());
    for (const Task& t : two.config.tasks) CHECK(!t.ignored);
    CHECK(!hasMessage(two.warnings, {"recusada"}));
    CHECK(near(systemUtilization(two.config.tasks).total(), 1.0184));

    // Sem recusa, parseConfig e readConfig dão o mesmo resultado (D58).
    CHECK(sameResult(parse(P1_TEXT), parser::readConfig(P1_TEXT)));

    // B3-3: RM. Tabela 2.1 do capítulo: A(20,100), B(40,150), C(100,350):
    // U = 0,7524 <= 3(2^(1/3) − 1) = 0,7798 => aceitas. D(1,10): U = 0,8524
    // > 4(2^(1/4) − 1) = 0,7568 => recusada.
    const ParseResult rm = parse("RM;2;1\nA;FF0000;0;20;100\nB;00FF00;0;40;150\nC;0000FF;0;100;350\nD;FFFF00;0;1;10\n");
    CHECK(rm.ok());
    CHECK(!rm.config.tasks[2].ignored);
    CHECK(rm.config.tasks[3].ignored);
    CHECK(hasMessage(rm.warnings, {"'D' foi recusada", "U antes = 0,7524", "U com a tarefa = 0,8524",
                                   "teto RM = m·n(2^(1/n) − 1) = 1·4·(2^(1/4) − 1) = 0,7568"}));
    // G2 do Projeto A (RM perde prazo com U = 0,9714): com 1 CPU o teste
    // recusa T2 (0,9714 > 0,8284); com 2 CPUs o teto dobra (1,6569) e aceita.
    const ParseResult g2 = parse("RM;2;1\n" + G2_TASKS);
    CHECK(g2.config.tasks[1].ignored);
    CHECK(hasMessage(g2.warnings, {"'2' foi recusada", "0,9714 > teto RM", "1·2·(2^(1/2) − 1) = 0,8284"}));
    const ParseResult g2two = parse("RM;2;2\n" + G2_TASKS);
    CHECK(!g2two.config.tasks[1].ignored);
    // G2 no EDF: U = 0,9714 <= 1 => aceito (o EDF não perde prazo, G2).
    CHECK(!parse("EDF;2;1\n" + G2_TASKS).config.tasks[1].ignored);
    // U exatamente igual ao teto é aceito (EDF, U = 1/2 + 1/2 = 1).
    CHECK(!parse("EDF;2;1\n1;FF0000;0;1;2\n2;00FF00;0;2;4\n").config.tasks[1].ignored);

    // B3-4: servidores. PS/DS/SS entram como C_s/T_s; o BS não entra (R3).
    Utilization u;
    u.add(makeTask("T1", 2, 10));
    u.add(makeTask("PS01", 2, 10));
    u.add(makeTask("DS01", 1, 10));
    u.add(makeTask("SS01", 1, 20));
    u.add(makeTask("BS01", 9, 10));
    CHECK(near(u.total(), 0.2 + 0.2 + 0.1 + 0.05));
    CHECK_EQ(u.count(), 4);  // n do RM: o BS não conta
    const ParseResult ps = parse("EDF;2;1\nT1;FF0000;0;8;10\nPS01;00FF00;0;3;10\nBS01;0000FF;0;9;10\n");
    CHECK(ps.ok());
    CHECK(ps.config.tasks[1].ignored);   // 0,8 + 0,3 = 1,1 > 1
    CHECK(hasMessage(ps.warnings, {"'PS01' foi recusada", "servidor: C_s/T_s = 3/10 = 0,3000", "1,1000 > teto EDF"}));
    CHECK(!ps.config.tasks[2].ignored);  // o BS nunca é recusado: não soma nada
    const Admission bs = admit("EDF", 1, systemUtilization({makeTask("T1", 8, 10)}), makeTask("BS01", 9, 10));
    CHECK(bs.accepted);
    CHECK(bs.message.find("Background Server: não entra em U") != std::string::npos);

    // B3-5: esporádicas. Sem servidor concorrem direto (R1) e entram como
    // C/|periodo|; com servidor são atendidas por ele e não somam (B1.1).
    const ParseResult direct = parse("EDF;2;1\nT1;FF0000;0;8;10\nE;00FF00;0;3;-10;;0,10\n");
    CHECK(direct.config.tasks[1].ignored);  // 0,8 + 0,3 = 1,1 > 1
    CHECK(hasMessage(direct.warnings, {"'E' foi recusada", "esporádica sem servidor: C/|periodo| = 3/10 = 0,3000"}));
    const ParseResult served = parse("EDF;2;1\nT1;FF0000;0;8;10\nBS01;0000FF;0;1;10\nE;00FF00;0;3;-10;;0,10\n");
    CHECK(!served.config.tasks[2].ignored);
    CHECK(near(systemUtilization(served.config.tasks).total(), 0.8));
    // Um servidor que entra depois tira a parcela das esporádicas já aceitas.
    Utilization withSporadic;
    withSporadic.add(makeTask("T1", 8, 10));
    withSporadic.add(makeTask("E", 1, -10));
    CHECK(near(withSporadic.total(), 0.9));
    CHECK_EQ(withSporadic.count(), 2);
    withSporadic.add(makeTask("BS01", 1, 10));
    CHECK(near(withSporadic.total(), 0.8));
    CHECK_EQ(withSporadic.count(), 1);

    // B3-6: aperiódica é avaliada e aceita: não entra em U (Q-B11, D51).
    const ParseResult aper = parse("EDF;2;1\nT1;FF0000;0;10;10\nA;00FF00;0;50;0\n");
    CHECK(aper.ok());
    CHECK(!aper.config.tasks[1].ignored);
    const Admission a1 = admit("EDF", 1, systemUtilization({makeTask("T1", 10, 10)}), makeTask("A", 50, 0));
    CHECK(a1.accepted);
    CHECK(a1.message.find("aperiódica sem servidor, execução única: não entra em U") != std::string::npos);

    // B3-7: todas recusadas: o arquivo carrega (A3.3.7) com o aviso de
    // "nenhuma tarefa para simular", e a simulação termina no instante 0.
    const ParseResult none = parse("EDF;2;1\n1;FF0000;0;5;4;4\n");
    CHECK(none.ok());
    CHECK(none.config.tasks[0].ignored);
    CHECK(hasMessage(none.warnings, {"Nenhuma tarefa para simular"}));
    Simulator empty;
    CHECK(empty.load(none.config));
    CHECK(empty.isFinished());
}

// AddTask durante a execução passa pelo teste [B3] (D54): recusa com o motivo
// no EditResult; terminadas não contam; aceita devolve a conta como aviso.
static void testAdmissionEdits() {
    // Sistema t01..t04 do professor (EDF, 1 CPU, U = 0,8605).
    Simulator sim = loadSim("EDF;2;1\n" + PROF_EDF_TASKS.substr(0, PROF_EDF_TASKS.find("t05")));
    CHECK_EQ(sim.current().tasks.size(), 4u);
    stepTo(sim, 2);
    Edit add = makeEdit(EditKind::AddTask);
    add.newTask.id = "t05";
    add.newTask.color = "005500";
    add.newTask.arrival = 2;
    add.newTask.duration = 15;
    add.newTask.period = 95;
    add.newTask.deadline = 95;
    expectRefused(sim, add, "'t05' foi recusada");
    expectRefused(sim, add, "U antes = 0,8605; U com a tarefa = 1,0184 > teto EDF = m = 1");

    // Aperiódica: aceita, e a avaliação volta como aviso (ok = true).
    Edit aper = makeEdit(EditKind::AddTask);
    aper.newTask.id = "A";
    aper.newTask.arrival = 2;
    aper.newTask.duration = 3;
    aper.newTask.period = 0;
    const EditResult accepted = sim.applyEdit(aper);
    CHECK(accepted.ok);
    CHECK(accepted.message.find("'A' foi aceita") != std::string::npos);

    // Removida (Terminated) não conta mais: sem t01, U = 0,5176 + 0,1579.
    CHECK(sim.applyEdit(makeEdit(EditKind::Remove, 0)).ok);
    const EditResult later = sim.applyEdit(add);
    CHECK(later.ok);
    CHECK(later.message.find("U com a tarefa = 0,6755 <= teto EDF") != std::string::npos);

    // Com 2 CPUs (edição do sistema), t05 cabe: teto 2. As outras edições não
    // reavaliam o sistema (D56).
    Simulator wide = loadSim("EDF;2;1\n" + PROF_EDF_TASKS.substr(0, PROF_EDF_TASKS.find("t05")));
    CHECK(wide.applyEdit(makeEdit(EditKind::SetCpuCount, -1, 2)).ok);
    CHECK(wide.applyEdit(add).ok);
    CHECK(wide.applyEdit(makeEdit(EditKind::SetCpuCount, -1, 1)).ok);  // não reavalia
    CHECK(wide.applyEdit(makeEdit(EditKind::SetDuration, 0, 30)).ok);   // não reavalia
    wide.runToEnd();
    CHECK(noViolations(checkInvariants(wide.history())));
}

// -----------------------------------------------------------------------------
// Revisão final do B (docs/testes.md §7f): correções D66–D72
// -----------------------------------------------------------------------------

static void testReviewFixes() {
    using V = std::vector<Tick>;

    // R-1 (D66) — intervalo ativo do SS pela regra do capítulo, 1 CPU, RM:
    // A(2,5) > SS(C=2, T=10). A executa desde 0, então o nível do SS já está
    // ativo em 0 (capítulo §2.8.1: pi ativo quando pi <= ps; Fig. 2.17, t = 0).
    // C chega em 1 (dur. 1) e executa em 2 pelo SS; em 3 a CPU fica livre e o
    // intervalo [0, 3) fecha: reposição de 1 em 0 + 10 = 10 (a regra antiga,
    // "pedido pendente e capacidade", dava 11).
    {
        const std::vector<SystemSnapshot> h =
            runConfig("RM;2;1\nA;FF0000;0;2;5;5\nSS01;00AA00;0;2;10;10\nC;AA00AA;1;1;0\n");
        const int SS = 1, C = 2;
        CHECK_EQ(h[0].tasks[SS].ssIntervalStart, 0);
        CHECK_EQ(h[2].tasks[C].servedBy, SS);
        CHECK_EQ(h[3].tasks[SS].ssIntervalStart, -1);
        CHECK_EQ(replenishmentsAt(h, 3, SS), std::string("(10,1)"));
        CHECK_EQ(budgetAt(h, 9, SS), 1);
        CHECK_EQ(budgetAt(h, 10, SS), 2);
        CHECK(occTicks(h, OccurrenceType::BudgetReplenished, SS) == V({10}));
    }

    // R-2 (D66) — um intervalo só enquanto o nível continua ativo: A(2,4) >
    // SS(C=2, T=10). C chega em 3 e executa em 3 (abre o intervalo em 3); A
    // executa em 4 e 5 (nível ainda ativo); D chega em 5 e executa em 6. O
    // consumo das duas (2) volta junto em 3 + 10 = 13. A capacidade acaba
    // depois do tick 6 e fecha o intervalo. (Com a regra antiga: +1 em 13 e
    // +1 em 15.)
    {
        const std::vector<SystemSnapshot> h =
            runConfig("RM;2;1\nA;FF0000;0;2;4;4\nSS01;00AA00;0;2;10;10\nC;AA00AA;3;1;0\nD;0000FF;5;1;0\n");
        const int SS = 1;
        CHECK_EQ(gridOf(h, 0, 8), std::string("A A - C A A D -"));
        CHECK_EQ(h[3].tasks[SS].ssIntervalStart, 3);
        CHECK_EQ(h[5].tasks[SS].ssIntervalStart, 3);
        CHECK_EQ(replenishmentsAt(h, 7, SS), std::string("(13,2)"));
        CHECK_EQ(budgetAt(h, 12, SS), 0);
        CHECK_EQ(budgetAt(h, 13, SS), 2);
    }

    // R-3 (D71) — sem sorteio quando o servidor está sozinho no grupo: 2 CPUs,
    // T1 (período 10) fica com uma; SS01 (período 20) tem A1 e A2 e só uma
    // CPU livre. Não há empate: A1 (primeira na fila, FIFO) executa e nenhum
    // ícone de sorteio aparece.
    {
        const std::vector<SystemSnapshot> h =
            runConfig("RM;1;2\nT1;FF0000;0;5;10;10\nSS01;00AA00;0;4;20;20\nA1;AA00AA;0;2;0\nA2;0000FF;0;2;0\n");
        CHECK_EQ(countOcc(h, OccurrenceType::TieBreakDraw, -1), 0);
        CHECK_EQ(taskOn(h, 0, 0) + taskOn(h, 0, 1), std::string("T1A1"));
    }
    // Empate de verdade continua sorteando (G3: 3 tarefas iguais, 2 CPUs).
    CHECK(countOcc(runConfig(G3_TEXT), OccurrenceType::TieBreakDraw, -1) > 0);

    // R-4 (D68) — DS no teste do RM pela eq. [19] do capítulo:
    // U_P <= m·ln((U_DS + 2)/(2·U_DS + 1)). Com U_DS = 1/5 = 0,2 o teto é
    // ln(2,2/1,4) = 0,4520. T1 (0,3) cabe; T2 (0,2) levaria U_P a 0,5:
    // recusada (pelo teste antigo, U = 0,7 <= 0,7798 seria aceita). No EDF o
    // DS é periódica comum (R4): U = 0,7 <= 1, aceita.
    {
        Utilization u = systemUtilization({makeTask("T1", 3, 10), makeTask("DS01", 1, 5)});
        CHECK(near(u.load("RM"), 0.3));
        CHECK(near(u.ceiling("RM", 1), 0.4520));
        CHECK(near(u.ceiling("RM", 2), 0.9040));     // × m (R10)
        CHECK(near(u.load("EDF"), 0.5));
        const Admission rm = admit("RM", 1, u, makeTask("T2", 2, 10));
        CHECK(!rm.accepted);
        CHECK(rm.message.find("eq. [19]") != std::string::npos);
        CHECK(rm.message.find("U periódica (sem os DS) com a tarefa = 0,5000 > ") != std::string::npos);
        CHECK(admit("EDF", 1, u, makeTask("T2", 2, 10)).accepted);
        CHECK(admit("RM", 2, u, makeTask("T2", 2, 10)).accepted);   // 0,5 <= 0,9040
        // O DS que chega depois baixa o teto: T1 + T2 = 0,5 > 0,4520, recusado.
        const Admission ds = admit("RM", 1, systemUtilization({makeTask("T1", 3, 10), makeTask("T2", 2, 10)}),
                                   makeTask("DS01", 1, 5));
        CHECK(!ds.accepted);
        CHECK(ds.message.find("Deferrable Server: U_DS = C_s/T_s = 1/5 = 0,2000") != std::string::npos);
        // PS e SS continuam como periódicas comuns no RM (capítulo p. 51 e 55).
        CHECK(admit("RM", 1, systemUtilization({makeTask("T1", 3, 10), makeTask("PS01", 1, 5)}),
                    makeTask("T2", 2, 10)).accepted);
    }

    // R-5 (D42) — o BS não recebe os avisos de prazo/duração do período, que
    // contradiriam o aviso de que esses campos não limitam nada.
    {
        const ParseResult bs = parse("RM;2;1\nT1;FF0000;0;1;5;5\nBS01;00FF00;0;7;3;\nA;0000FF;0;2;0\n");
        CHECK(bs.ok());
        CHECK(hasMessage(bs.warnings, {"Linha 3", "'BS01'", "Background Server"}));
        CHECK(!hasMessage(bs.warnings, {"'BS01'", "duração"}));
        CHECK(!hasMessage(bs.warnings, {"'BS01'", "Usando o período"}));
        CHECK_EQ(bs.config.tasks[1].deadline, 3);
    }

    // R-6 (D72) — o SS só tem seta de chegada no ingresso: a ativação dele não
    // repõe nada (a reposição tem ícone próprio). PS e DS seguem com a seta a
    // cada ativação, porque nela a capacidade volta cheia.
    {
        const std::vector<SystemSnapshot> h = runConfig(PROF_SS_TEXT);
        CHECK(occTicks(h, OccurrenceType::Arrival, 0) == V({0}));
        const std::vector<SystemSnapshot> ps =
            runConfig("RM;2;1\nPS01;808000;0;2;10;10\nA;FF0000;0;8;20;20\nC;00AA00;10;2;0\n");
        const V arrivals = occTicks(ps, OccurrenceType::Arrival, 0);
        CHECK(arrivals.size() >= 3 && V(arrivals.begin(), arrivals.begin() + 3) == V({0, 10, 20}));
    }

    // R-7 (D70) — AddTask de esporádica sem instantes: recusada com o motivo
    // (no arquivo ela fica listada como ignorada; criada na mão, não entra).
    {
        Simulator sim = loadSim(G1_TEXT);
        Edit add = makeEdit(EditKind::AddTask);
        add.newTask.id = "S";
        add.newTask.duration = 1;
        add.newTask.period = -5;
        expectRefused(sim, add, "não seria simulada");
    }
}

// -----------------------------------------------------------------------------
// Ids livres (docs/testes.md §7g, D73): o professor disse que o id não precisa
// seguir um padrão. Qualquer caractere menos ';' é aceito, e a comparação sem
// diferenciar maiúsculas vale também para letras com acento.
// -----------------------------------------------------------------------------

static void testFreeIds() {
    // ID-1: caracteres especiais carregam, simulam e voltam iguais ao salvar.
    const std::string text = "RM;1;1\n"
                             "T@1;E6194B;0;1;20;20\n"
                             "@;3CB44B;0;1;20;20\n"
                             "tarefa #2!;4363D8;0;1;20;20\n"
                             "a<b>&c;F58231;0;1;20;20\n"
                             "ação;911EB4;0;1;20;20\n"
                             "X$%;42D4F4;3;1;0\n";
    const ParseResult r = parse(text);
    CHECK(r.ok());
    CHECK_EQ(r.config.tasks.size(), 6u);
    const std::vector<std::string> ids = {"T@1", "@", "tarefa #2!", "a<b>&c", "ação", "X$%"};
    for (std::size_t i = 0; i < ids.size() && i < r.config.tasks.size(); ++i) {
        CHECK_EQ(r.config.tasks[i].id, ids[i]);
        CHECK(!r.config.tasks[i].ignored);
    }
    Simulator sim;
    CHECK(sim.load(r.config));
    CHECK(sim.runToEnd().finished);
    const ParseResult again = parse(parser::serializeConfig(r.config));
    CHECK(again.ok());
    for (std::size_t i = 0; i < ids.size() && i < again.config.tasks.size(); ++i) {
        CHECK_EQ(again.config.tasks[i].id, ids[i]);
    }

    // ID-2: maiúsculas e minúsculas com acento contam como o mesmo id [A3.3.2].
    const std::vector<std::pair<std::string, std::string>> same = {
        {"ação", "AÇÃO"}, {"Ñandu", "ñANDU"}, {"ÿ1", "Ÿ1"}, {"ā", "Ā"}, {"ĺ", "Ĺ"}, {"ž", "Ž"}, {"ı", "I"}};
    for (const auto& [first, second] : same) {
        const ParseResult dup = parse("RM;1;1\n" + first + ";E6194B;0;1;20;20\n" + second + ";3CB44B;0;1;20;20\n");
        CHECK(!dup.ok());
        CHECK(hasMessage(dup.errors, {"Linha 3", "'" + second + "'", "linha 2"}));
    }
    // Símbolos e letras diferentes continuam diferentes: × (U+00D7) e ÷ (U+00F7)
    // não são maiúscula/minúscula um do outro; "é" e "e" são letras distintas.
    CHECK(parse("RM;1;1\na×;E6194B;0;1;20;20\na÷;3CB44B;0;1;20;20\n").ok());
    CHECK(parse("RM;1;1\né;E6194B;0;1;20;20\ne;3CB44B;0;1;20;20\n").ok());

    // ID-3: arquivo em ANSI (Windows-1252) é convertido para UTF-8 antes da
    // comparação: "ação" e "AÇÃO" também colidem nele.
    const ParseResult ansi = parse("RM;1;1\na\xE7\xE3o;E6194B;0;1;20;20\nA\xC7\xC3O;3CB44B;0;1;20;20\n");
    CHECK(!ansi.ok());
    CHECK(hasMessage(ansi.errors, {"Linha 3", "'AÇÃO'", "linha 2"}));

    // ID-4: a Tela 4 (AddTask) usa a mesma regra do parser.
    Simulator add = loadSim("RM;1;1\nação;E6194B;0;1;20;20\n");
    Edit e = makeEdit(EditKind::AddTask);
    e.newTask.id = "AÇÃO";
    e.newTask.duration = 1;
    e.newTask.period = 20;
    expectRefused(add, e, "já é usado");
    e.newTask.id = "a<b>&c";
    CHECK(add.applyEdit(e).ok);
    CHECK_EQ(add.current().tasks.back().id, std::string("a<b>&c"));
}

// Executa todos os testes e imprime o placar "N checks, M falhas".
int main(int argc, char* argv[]) {
    // 'sim_tests --grid': imprime as grades de G1, G2 (RM e EDF) e G3 e sai.
    if (argc > 1 && std::string(argv[1]) == "--grid") {
        std::cout << "G1 (RM, 1 CPU)\n";
        printGrid(runConfig(G1_TEXT), 14);
        std::cout << "\nG2 (RM, 1 CPU)\n";
        printGrid(runConfig("RM;2;1\n" + G2_TASKS), 15);
        std::cout << "\nG2 (EDF, 1 CPU)\n";
        printGrid(runConfig("EDF;2;1\n" + G2_TASKS), 15);
        std::cout << "\nG3 (EDF, 2 CPUs, semente 1)\n";
        printGrid(runConfig(G3_TEXT), 9);
        return 0;
    }
    // 'sim_tests --rapido': tudo igual, mas o fuzz roda 500 sistemas em vez de
    // 10 000 (segundos em vez de ~20 s), para o dia a dia. Antes de integrar
    // na main, rodar o completo (sem argumentos).
    const bool quick = argc > 1 && std::string(argv[1]) == "--rapido";

    testBuildSmoke();
    testSerializeSnapshot();
    testModelDefaults();
    testNaturalIdLess();
    testInvariantChecker();
    testParserFormatting();
    testParserSystemAndIds();
    testParserColors();
    testParserNumbers();
    testParserScope();
    testParserRoundTrip();
    testParserSporadic();
    testParserRobustness();
    testGoldenG1();
    testGoldenG2();
    testGoldenG3();
    testGoldenG4();
    testFifoExtensibility();
    testFuzz(quick ? 500 : 10000);
    testGoldenG5();
    testGoldenG6();
    testEditKinds();
    testRunToEnd();
    testStepSpeed();
    testEditFuzz(quick ? 30 : 200);
    testEditFuzz(quick ? 30 : 200, true);
    testAperiodicEngine();
    testAperiodicEdits();
    testAperiodicFuzz(quick ? 100 : 1000);
    testServerEngine();
    testGanttCells();
    testServerEdits();
    testServerFuzz(quick ? 100 : 1000);
    testAdmission();
    testAdmissionEdits();
    testReviewFixes();
    testFreeIds();

    std::cout << g_checks << " checks, " << g_fails << " falhas\n";
    return g_fails == 0 ? 0 : 1;
}
