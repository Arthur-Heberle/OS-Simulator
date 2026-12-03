// =============================================================================
// Scheduler.cpp — RM, EDF, critérios de desempate [A4.3], registro de
// algoritmos [A4.2] e hash do sorteio (D14). Contrato em Scheduler.h.
// Etapa B1: chave RM da aperiódica/esporádica sem servidor (Q-B4, D35).
// Etapa B3: teste de escalonabilidade (Utilization, utilizationCeiling,
// admit; D49–D58).
// =============================================================================
#include "Scheduler.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>

// RM: prioridade fixa, menor período primeiro. Sem servidor, aperiódicas e
// esporádicas disputam CPU direto com as periódicas (resposta do professor no
// canal da turma, 26/11/2026), mas a aperiódica não tem período (0) e o da
// esporádica é negativo.
// PERGUNTA EM ABERTO Q-B4: que prioridade RM dar a uma aperiódica/esporádica?
// Padrão adotado (D35): o prazo relativo faz o papel do período na ordenação
// (na esporádica, por padrão, |periodo|, D33); sem prazo (0, D32) ela fica com
// a menor prioridade possível (NO_DEADLINE). Único ponto de decisão.
static Tick rmKey(const Task& t) {
    if (!isAperiodicKind(t)) return t.period;
    return t.deadline > 0 ? t.deadline : NO_DEADLINE;
}
// EDF: prazo absoluto da ocorrência corrente. Vale também para a aperiódica
// (NO_DEADLINE se sem prazo: fica atrás de todas) e para a esporádica.
static Tick edfKey(const Task& t) { return t.jobs.front().absDeadline; }

// Compara duas candidatas pela chave do algoritmo e depois pelos critérios de
// desempate do A4.3, nessa ordem. Devolve -1 se 'a' vem antes, 1 se 'b' vem
// antes e 0 se continuam empatadas. O sorteio (5) não entra aqui: um
// comparador aleatório tornaria o std::sort indefinido.
static int compareTasks(const Task& a, const Task& b, KeyFn key) {
    if (key(a) != key(b)) return key(a) < key(b) ? -1 : 1;

    // (1) A que já executava: evita uma troca de contexto desnecessária.
    bool aRunning = a.state == TaskState::Running;
    bool bRunning = b.state == TaskState::Running;
    if (aRunning != bRunning) return aRunning ? -1 : 1;

    // (2) Menor prazo absoluto da ocorrência corrente (Q11). Toda candidata
    // tem ocorrência pendente, então jobs.front() existe.
    Tick aDeadline = a.jobs.front().absDeadline;
    Tick bDeadline = b.jobs.front().absDeadline;
    if (aDeadline != bDeadline) return aDeadline < bDeadline ? -1 : 1;

    // (3) Menor instante de ingresso.
    if (a.arrival != b.arrival) return a.arrival < b.arrival ? -1 : 1;

    // (4) Menor duração.
    if (a.duration != b.duration) return a.duration < b.duration ? -1 : 1;

    return 0;
}

// Índices das tarefas que disputam CPU (isCandidate: prontas ou executando,
// não ignoradas, fora da fila de aperiódicas). hasServer é calculado uma vez,
// e não por tarefa, para o passo continuar linear no nº de tarefas.
static std::vector<int> candidates(const SystemSnapshot& s) {
    std::vector<int> result;
    const bool serverPresent = hasServer(s.tasks);
    for (int i = 0; i < static_cast<int>(s.tasks.size()); i++) {
        if (isCandidate(s.tasks[i], serverPresent))
            result.push_back(i);
    }
    return result;
}

PriorityGroups orderAndGroup(const SystemSnapshot& s, KeyFn key) {
    std::vector<int> order = candidates(s);

    // stable_sort mantém a ordem original entre empatadas: resultado determinístico.
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return compareTasks(s.tasks[a], s.tasks[b], key) < 0;
    });

    PriorityGroups groups;
    for (int index : order) {
        // Com a lista ordenada, um empate só pode ser com o último grupo.
        bool tied = !groups.empty() &&
                    compareTasks(s.tasks[groups.back().front()], s.tasks[index], key) == 0;
        if (tied)
            groups.back().push_back(index);
        else
            groups.push_back({index});
    }
    return groups;
}

PriorityGroups scheduleRM(const SystemSnapshot& s) {
    return orderAndGroup(s, rmKey);
}

PriorityGroups scheduleEDF(const SystemSnapshot& s) {
    return orderAndGroup(s, edfKey);
}

// ---------------------------------------------------------------------------
// Registro [A4.2]
// ---------------------------------------------------------------------------

// Nome em maiúsculas, a forma usada como chave do registro [A3.3.2].
static std::string toUpperName(std::string name) {
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

// Mapa nome -> função. Variável estática local: criada na primeira chamada,
// sem depender da ordem de inicialização de globais entre arquivos. Um
// algoritmo embutido novo é uma função-chave e uma linha nesta tabela.
static std::map<std::string, SchedulerFn>& registry() {
    static std::map<std::string, SchedulerFn> table = {
        {"RM",  scheduleRM},
        {"EDF", scheduleEDF},
    };
    return table;
}

void registerScheduler(const std::string& name, SchedulerFn fn) {
    registry()[toUpperName(name)] = fn;
}

SchedulerFn findScheduler(const std::string& name) {
    auto it = registry().find(toUpperName(name));
    return it == registry().end() ? nullptr : it->second;
}

std::vector<std::string> schedulerNames() {
    std::vector<std::string> names;
    for (const auto& entry : registry()) names.push_back(entry.first);  // std::map já vem ordenado
    return names;
}

// splitmix64 (Steele, Lea e Flood, 2014): curto, espalha bem os bits e dá o
// mesmo resultado em qualquer compilador, o que std::uniform_int_distribution
// não garante. Os três parâmetros são misturados em sequência.
uint64_t tieHash(uint64_t seed, Tick now, int taskIndex) {
    auto mix = [](uint64_t x) {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31);
    };
    uint64_t h = mix(seed);
    h = mix(h ^ static_cast<uint64_t>(now));
    h = mix(h ^ static_cast<uint64_t>(taskIndex));
    return h;
}

// ---------------------------------------------------------------------------
// Teste de escalonabilidade [B3] (D49–D58)
// ---------------------------------------------------------------------------

// Tolerância das comparações em ponto flutuante: U igual ao teto (ex.: EDF
// com U = 1 exato) é aceito, e o arredondamento de 12/35 + ... não deve
// recusar por 10^-16.
static constexpr double ADMISSION_EPSILON = 1e-9;

// Parcela fixa de uma tarefa: periódica (C/T) ou servidor PS/DS/SS (C_s/T_s).
// O BS não entra (R3). 0 para quem não entra (ou entra só sem servidor).
static double fixedShare(const Task& t) {
    if (t.server == ServerType::BS) return 0.0;  // R3: só a carga periódica é garantida
    if (t.kind == TaskKind::Periodic && t.period > 0) {
        return static_cast<double>(t.duration) / static_cast<double>(t.period);
    }
    return 0.0;
}

// Parcela da esporádica se ela concorrer direto (sem servidor, R1):
// C/|periodo|, o intervalo mínimo faz o papel do período (capítulo p. 21).
static double sporadicShare(const Task& t) {
    if (t.kind != TaskKind::Sporadic || t.period == 0) return 0.0;
    return static_cast<double>(t.duration) / static_cast<double>(std::llabs(t.period));
}

void Utilization::add(const Task& t) {
    if (isServer(t)) serverPresent = true;
    if (t.kind == TaskKind::Sporadic) {
        sporadicSum += sporadicShare(t);
        ++sporadicCount;
        return;
    }
    // PERGUNTA EM ABERTO Q-B11: como o teste avalia uma aperiódica? O capítulo
    // não traz teste de aceitação para ela (remete a [But97]). Padrão adotado
    // (D51): ela é avaliada, mas não entra em U. Sem servidor, tem uma única
    // execução e nenhuma utilização de longo prazo; com servidor, é atendida
    // pela capacidade dos servidores, que já passou pelo teste. Único ponto de
    // decisão: trocar a regra é mudar este retorno.
    if (t.kind == TaskKind::Aperiodic) return;
    const double share = fixedShare(t);
    if (share > 0) {
        fixedSum += share;
        ++fixedCount;
    }
}

double Utilization::total() const {
    return fixedSum + (serverPresent ? 0.0 : sporadicSum);
}

// n do RM (D52): as tarefas cuja parcela entra em U. Esporádicas com servidor,
// aperiódicas e o BS não são "tarefas da fórmula", porque não somam nada.
int Utilization::count() const {
    return fixedCount + (serverPresent ? 0 : sporadicCount);
}

Utilization systemUtilization(const std::vector<Task>& tasks) {
    Utilization u;
    for (const Task& t : tasks) {
        // Ignorada (inclusive recusada pelo teste) ou terminada não ocupa mais
        // CPU (D54).
        if (t.ignored || t.state == TaskState::Terminated) continue;
        u.add(t);
    }
    return u;
}

double utilizationCeiling(const std::string& algorithm, int cpuCount, int n) {
    const double m = std::max(1, cpuCount);
    // R10: teto do algoritmo × nº de CPUs. RM: Liu & Layland [2] do capítulo,
    // n(2^(1/n) - 1); com n = 0 não há o que testar e o teto é o de 1 tarefa.
    if (algorithm == "RM") {
        const double tasks = std::max(1, n);
        return m * tasks * (std::pow(2.0, 1.0 / tasks) - 1.0);
    }
    // EDF: teto 1 por CPU (equação [3] do capítulo). Outro algoritmo do
    // registro (ex.: o FIFO dos testes) não tem teto próprio no capítulo: usa
    // o limite geral U <= m (capítulo p. 21) (D53).
    return m;
}

// Número com 4 casas decimais e vírgula, como se escreve em português. Feito
// à mão para não depender do locale do processo (a interface Qt pode mudá-lo).
static std::string decimal(double x) {
    const long long scaled = std::llround(x * 10000.0);
    std::string frac = std::to_string(std::llabs(scaled) % 10000);
    frac.insert(0, 4 - frac.size(), '0');
    return (scaled < 0 ? "-" : "") + std::to_string(std::llabs(scaled) / 10000) + "," + frac;
}

// Como a tarefa entra (ou por que não entra) em U, com a conta [A5].
// 'serverPresent' = há servidor no conjunto com a tarefa.
static std::string shareText(const Task& t, bool serverPresent) {
    const std::string c = std::to_string(t.duration);
    if (t.server == ServerType::BS) {
        return "Background Server: não entra em U (R3: executa só nas CPUs que nenhuma outra tarefa usa)";
    }
    if (isServer(t)) {
        return "servidor: C_s/T_s = " + c + "/" + std::to_string(t.period) + " = " + decimal(fixedShare(t));
    }
    if (t.kind == TaskKind::Aperiodic) {
        return serverPresent ? "aperiódica atendida pela capacidade dos servidores (já testada): não entra em U"
                             : "aperiódica sem servidor, execução única: não entra em U";
    }
    if (t.kind == TaskKind::Sporadic) {
        return serverPresent ? "esporádica atendida pelos servidores: não entra em U (B1.1)"
                             : "esporádica sem servidor: C/|periodo| = " + c + "/" +
                                   std::to_string(std::llabs(t.period)) + " = " + decimal(sporadicShare(t));
    }
    return "C/T = " + c + "/" + std::to_string(t.period) + " = " + decimal(fixedShare(t));
}

// Fórmula do teto com os números (D53).
static std::string ceilingText(const std::string& algorithm, int m, int n, double ceiling) {
    const std::string mText = std::to_string(m);
    if (algorithm == "RM") {
        const std::string nText = std::to_string(std::max(1, n));
        return "teto RM = m·n(2^(1/n) − 1) = " + mText + "·" + nText + "·(2^(1/" + nText + ") − 1) = " +
               decimal(ceiling);
    }
    if (algorithm == "EDF") return "teto EDF = m = " + mText;
    return "teto = m = " + mText + " (" + algorithm + " não tem teto próprio no capítulo)";
}

Admission admit(const std::string& algorithm, int cpuCount, const Utilization& accepted,
                const Task& candidate) {
    Utilization with = accepted;
    with.add(candidate);
    const int m = std::max(1, cpuCount);
    const double before = accepted.total();
    const double after = with.total();
    const double ceiling = utilizationCeiling(algorithm, m, with.count());

    // Recusa só quem aumenta U e leva U acima do teto (D55). Quem não aumenta
    // U (aperiódica, BS, esporádica com servidor, servidor que tira a parcela
    // das esporádicas) não piora o sistema, então é aceito.
    const bool raises = after > before + ADMISSION_EPSILON;
    Admission result;
    result.accepted = !raises || after <= ceiling + ADMISSION_EPSILON;
    const bool fits = after <= ceiling + ADMISSION_EPSILON;
    result.message = "Teste de escalonabilidade (" + algorithm + ", m = " + std::to_string(m) +
                     " CPU(s), n = " + std::to_string(with.count()) + "): a tarefa '" + candidate.id + "' foi " +
                     (result.accepted ? "aceita" : "recusada") + ". Parcela: " +
                     shareText(candidate, with.serverPresent) + ". U antes = " + decimal(before) +
                     "; U com a tarefa = " + decimal(after) + (fits ? " <= " : " > ") +
                     ceilingText(algorithm, m, with.count(), ceiling) + ".";
    // Caso raro: o sistema já passou do teto por uma edição que não reavalia
    // (D56), e a tarefa nova não aumenta U.
    if (result.accepted && !fits) result.message += " A tarefa não aumenta U, por isso foi aceita.";
    return result;
}
