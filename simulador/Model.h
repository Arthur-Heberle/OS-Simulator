// =============================================================================
// Model.h — Tipos de dados do núcleo: o contrato entre o motor, que produz o
// histórico, e a interface, que o exibe (design.md §5).
//
// Contém o TCB (Task) e suas ocorrências (Job), o processador (CPU), os eventos
// desenhados no Gantt (Occurrence), o estado completo de um instante
// (SystemSnapshot), a configuração lida do arquivo (Config, ParseResult) e os
// pedidos de edição manual (Edit).
//
// Só dados: a lógica fica em funções livres (D21). Não há ponteiros entre as
// structs (as referências são índices), para que um SystemSnapshot possa ser
// copiado por valor no histórico (D16). Alterações neste arquivo são
// combinadas com a dupla antes.
//
// Requisitos: A1.2, A1.3, A2.1, A2.2, A3.3.5, A4.3, A4.4, B1.1, B1.2, B1.3,
// B2, B2.1, B2.2, B4.
// Decisões: D1, D2, D3, D5, D6, D7, D12, D14, D21, D24, D31–D37, D39–D47,
// D59–D61, D63, D65, D66.
// =============================================================================
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// Máximo de CPUs aceito no arquivo e na edição [RG2]. Justificativa em D12.
inline constexpr int MAX_CPUS = 64;

// ---------------------------------------------------------------------------
// Tarefa (TCB) e ocorrências
// ---------------------------------------------------------------------------

// Relógio global, em ticks (D3). 64 bits: com números do arquivo de até 10^9,
// os instantes calculados passam do limite de um int.
using Tick = long long;

// Ocorrências por tarefa periódica: a tarefa termina ao concluir 10 [A4.4].
// PERGUNTA EM ABERTO Q-A8: "executar 10 vezes" = 10 ocorrências concluídas?
// Padrão adotado: libera 10 ocorrências e termina quando as 10 concluem (D6).
constexpr int PERIODIC_ACTIVATION_LIMIT = 10;

// Prazo absoluto de uma ocorrência sem prazo: aperiódica com prazo 0 ou vazio
// no arquivo (D32). O maior Tick nunca é alcançado pelo relógio, então a
// perda de prazo (absDeadline <= tick) nunca é registrada para ela.
inline constexpr Tick NO_DEADLINE = std::numeric_limits<Tick>::max();

// Estados da tarefa (D1). Cada estado corresponde a uma fila com semântica
// própria (resposta Q3) e tem um desenho próprio no Gantt (D2).
enum class TaskState {
    NotArrived,  // antes da primeira ativação
    Ready,       // tem ocorrência pendente e espera CPU na fila global
    Running,     // executando em uma CPU
    Dormant,     // concluiu a ocorrência do período e espera a próxima ativação
    Suspended,   // impedida de executar: manual no A; mutex/E/S no B (blockReason)
    Terminated   // concluiu todas as ocorrências (activationLimit) ou foi encerrada pelo usuário
};

// Tipo de tarefa e de servidor (design.md §14). O parser escolhe o tipo pelo
// sinal do período: > 0 periódica, 0 aperiódica [B1.2], < 0 esporádica
// [B1.3]. Um servidor continua com kind = Periodic, porque o B2 o define como
// tarefa periódica (e a resposta do professor manda tratá-lo como tal, R4);
// o que o distingue é ServerType, lido do id (D37, D39).
enum class TaskKind   { Periodic, Aperiodic, Sporadic };
enum class ServerType { None, BS, PS, DS, SS };

// Reposição de capacidade agendada de um Sporadic Server (D45, R9): no
// instante 'at', o servidor recupera 'amount' unidades, exatamente o que
// consumiu no intervalo ativo que começou em at − período.
struct Replenishment {
    Tick at = 0;      // instante da reposição = início do intervalo ativo + T_s
    Tick amount = 0;  // capacidade consumida naquele intervalo
};

// Uma ocorrência (job) de uma tarefa (D5): cada período da periódica, a única
// ativação da aperiódica, cada instante da esporádica. Uma ativação que chega
// antes de a anterior terminar é enfileirada, não descartada, porque a tarefa
// que perde o prazo continua executando [A3.3].
struct Job {
    Tick release = 0;      // instante da ativação
    Tick absDeadline = 0;  // release + prazo (NO_DEADLINE se sem prazo): chave do EDF e critério (2) [A4.3]
    Tick duration = 0;     // tempo de execução desta ocorrência
    Tick remaining = 0;    // tempo que falta executar
    bool missed = false;   // perda de prazo já registrada (D9: uma vez por ocorrência)
};

// TCB: todas as informações de uma tarefa, antes, durante e depois da
// simulação, numa única estrutura [A1.3].
struct Task {
    // Campos do arquivo de configuração
    std::string id;                // identificador único; texto, porque o Projeto B usa ids como "BS01"
    std::string color = "FFFFFF";  // cor RGB hexadecimal, em maiúsculas (ex.: "F0E0D0")
    Tick arrival = 0;              // instante de ingresso (primeira ativação)
    Tick duration = 0;             // tempo de execução de cada ocorrência
    // Período como veio do arquivo: > 0 periódica; 0 aperiódica [B1.2]; < 0
    // esporádica, com |period| = intervalo mínimo entre ocorrências [B1.3].
    // O valor é guardado sem mudar o sinal, para o TCB mostrar o que o
    // arquivo disse e "Salvar configuração" escrever o mesmo texto.
    Tick period = 0;
    // Prazo relativo à ativação. Vazio ou 0 no arquivo: periódica = período
    // (D8); esporádica = |período| (D33); aperiódica = 0, que quer dizer "sem
    // prazo" (D32).
    Tick deadline = 0;
    // PERGUNTA EM ABERTO Q-B1: quais eventos (mutex, E/S) a lista_eventos pode
    // ter além dos instantes da esporádica? Padrão adotado: guardar o texto e
    // só interpretar os instantes da esporádica (D30, D31).
    std::string rawEvents;         // lista_eventos sem interpretação
    // Instantes de liberação da esporádica [B1.3], relativos ao ingresso, em
    // ordem crescente e já validados pelo parser (intervalo mínimo, D31, D70).
    // Vetor sem limite de tamanho, porque pode haver inúmeros eventos [A3.3.5].
    // Vazio nas periódicas e aperiódicas.
    std::vector<Tick> sporadicOffsets;
    TaskKind kind = TaskKind::Periodic;     // definido pelo sinal do período
    ServerType server = ServerType::None;   // pelo prefixo do id (D37); política na Etapa B2 (D39–D47)
    bool ignored = false;          // carregada mas não simulada (esporádica sem instantes ou que viola o mínimo, recusada pelo B3; D31, D49, D70)
    std::string ignoredReason;     // motivo mostrado ao usuário

    // Estado dinâmico
    TaskState state = TaskState::NotArrived;
    int cpu = -1;                  // CPU onde executa (índice em cpus); -1 = nenhuma
    int lastCpu = -1;              // última CPU usada: afinidade e migração (D10)
    std::vector<Job> jobs;         // ocorrências pendentes; a da frente é a corrente (D5)
    Tick nextRelease = 0;          // próxima ativação; começa em 'arrival' (esporádica: arrival + 1º instante)
    int released = 0;              // ocorrências já ativadas (até activationLimit)
    int completed = 0;             // ocorrências já concluídas

    // Estatísticas exibidas ao usuário [A1.5.1]
    Tick runTicks = 0, waitTicks = 0;        // ticks executando / ticks pronta sem CPU
    Tick firstStart = -1, finishTime = -1;   // primeiro instante em CPU / instante do término; -1 = ainda não
    int preemptions = 0, migrations = 0, deadlineMisses = 0;

    // Reservados para o Projeto B (sem uso no A)
    int basePriority = 0, effPriority = 0;  // herança e teto de prioridade
    std::string blockReason;                // causa da suspensão (manual no A; mutex, E/S no B)

    // Etapa B2 — servidores (D39–D47)
    // Capacidade restante do servidor PS/DS/SS (C_s = duration no máximo).
    // Cada CPU que executa uma aperiódica dele consome 1 por tick (R7). No BS
    // fica 0: ele não tem capacidade (R3).
    Tick serverBudget = 0;
    // Na aperiódica/esporádica: índice do servidor que a retirou da fila de
    // aperiódicas; -1 = livre (na fila ou sem servidor no sistema). A
    // aperiódica fica presa a esse servidor até concluir a ocorrência, mesmo
    // se ele perder a CPU ou a capacidade (B2.2, R5). Com cpus[c].taskIndex,
    // diz ao Gantt "o servidor X executa a aperiódica Y na CPU c".
    int servedBy = -1;
    // Só no Sporadic Server (R9, D45, D66): início do intervalo ativo aberto
    // (-1 = nenhum), capacidade consumida nele e reposições já agendadas. O
    // intervalo segue o capítulo: o SS está ativo quando ele executa ou
    // quando todas as CPUs estão com tarefas de prioridade >= à dele.
    Tick ssIntervalStart = -1;
    Tick ssConsumed = 0;
    std::vector<Replenishment> ssReplenishments;
};

// Ocorrência corrente da tarefa, ou nullptr se não há nenhuma pendente.
inline const Job* currentJob(const Task& t) {
    return t.jobs.empty() ? nullptr : &t.jobs.front();
}

// Aperiódica ou esporádica [B1.2, B1.3]. Onde ela espera depende de haver
// servidor no sistema (usesAperiodicQueue, D34).
inline bool isAperiodicKind(const Task& t) {
    return t.kind == TaskKind::Aperiodic || t.kind == TaskKind::Sporadic;
}

// Quantas ocorrências a tarefa libera ao todo; depois da última concluída ela
// termina. Periódica: 10 [A4.4] (D6). Aperiódica: 1, no ingresso [B1.2].
// Esporádica: uma por instante de lista_eventos [B1.3].
inline int activationLimit(const Task& t) {
    switch (t.kind) {
        case TaskKind::Aperiodic: return 1;
        case TaskKind::Sporadic:  return static_cast<int>(t.sporadicOffsets.size());
        default:                  return PERIODIC_ACTIVATION_LIMIT;
    }
}

// Instante da primeira ativação: o ingresso, ou ingresso + 1º instante da
// lista na esporádica [B1.3] ("criada em 10, instante 5 => pronta em 15").
inline Tick firstRelease(const Task& t) {
    if (t.kind == TaskKind::Sporadic && !t.sporadicOffsets.empty()) {
        return t.arrival + t.sporadicOffsets.front();
    }
    return t.arrival;
}

// Tipo de servidor indicado pelo id [B2]: "BS", "PS", "DS" ou "SS" seguido de
// um número inteiro ("xx"), sem diferenciar maiúsculas [A3.3.2]. Qualquer
// outro id devolve None. O parser só aplica isto a tarefas periódicas, porque
// o B2 define os servidores como tarefas periódicas (D37).
inline ServerType serverTypeFromId(const std::string& id) {
    if (id.size() < 3) return ServerType::None;
    for (std::size_t i = 2; i < id.size(); ++i) {
        if (id[i] < '0' || id[i] > '9') return ServerType::None;
    }
    auto upper = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };
    const std::string prefix{upper(id[0]), upper(id[1])};
    if (prefix == "BS") return ServerType::BS;
    if (prefix == "PS") return ServerType::PS;
    if (prefix == "DS") return ServerType::DS;
    if (prefix == "SS") return ServerType::SS;
    return ServerType::None;
}

// A tarefa é um servidor (BSxx/PSxx/DSxx/SSxx com período > 0) [B2] (D37)?
inline bool isServer(const Task& t) {
    return t.server != ServerType::None;
}

// Servidor com capacidade (PS, DS ou SS): consome serverBudget ao executar.
// O BS segue o capítulo e não tem capacidade (R3, D42).
inline bool usesBudget(const Task& t) {
    return t.server == ServerType::PS || t.server == ServerType::DS || t.server == ServerType::SS;
}

// Capacidade no instante 0 (e ao entrar por AddTask): cheia, C_s = duracao
// [B2.1]. O PS a perde na 1ª ativação se não houver aperiódica (D43).
inline Tick initialBudget(const Task& t) {
    return usesBudget(t) ? t.duration : 0;
}

// Há algum servidor (BSxx/PSxx/DSxx/SSxx) simulado e ainda vivo no sistema?
// Decide para onde vão as aperiódicas/esporádicas liberadas (D34, D35):
//  - sem servidor: resposta do professor no canal da turma (26/11/2026), "Se
//    não tiver nenhum servidor, as tarefas aperiódicas concorrem com as
//    periódicas diretamente": entram na fila de prontos comum e disputam CPU
//    pelo escalonador (RM/EDF) (R1);
//  - com servidor: entram na fila de aperiódicas, que só os servidores
//    atendem [B1.1, B2.2] (D39–D47).
// Servidor terminado não conta: se o usuário remove todos os servidores, as
// aperiódicas pendentes passam a concorrer direto, sem recriar nada (R2). Um
// servidor só termina sozinho quando não há aperiódica para ele (D47), então
// isso só muda algo depois de uma edição.
// Recebe o vetor inteiro porque o sistema muda durante a simulação (AddTask).
inline bool hasServer(const std::vector<Task>& tasks) {
    for (const Task& t : tasks) {
        if (!t.ignored && isServer(t) && t.state != TaskState::Terminated) return true;
    }
    return false;
}

// A tarefa espera na fila de aperiódicas (e não na fila de prontos)?
// 'serverPresent' = hasServer(tasks), calculado uma vez por quem chama.
inline bool usesAperiodicQueue(const Task& t, bool serverPresent) {
    return serverPresent && isAperiodicKind(t);
}

// Tarefa que disputa CPU pelo escalonador (RM, EDF, ...): pronta ou
// executando, simulada e fora da fila de aperiódicas. Sem servidor, a
// aperiódica/esporádica também disputa (resposta do professor, 26/11/2026).
// PS/DS/SS disputam como tarefas periódicas comuns (R4) quando têm trabalho
// e capacidade (estado Ready/Running, D46). O BS não entra no escalonador:
// ele só usa as CPUs que sobram depois de todas as candidatas (R3, D42).
inline bool isCandidate(const Task& t, bool serverPresent) {
    return !t.ignored && !usesAperiodicQueue(t, serverPresent) && t.server != ServerType::BS &&
           (t.state == TaskState::Ready || t.state == TaskState::Running);
}

// Estilo de uma célula do Gantt (tarefa × instante) [A2.1, B4] (D2, D59–D61).
// A regra "estado -> estilo" fica aqui, sem Qt, para o sim_tests poder testá-la
// (D63); o desenho de cada estilo está em GanttRenderer.cpp (drawBar).
enum class GanttCell {
    None,              // fora do sistema (NotArrived, Dormant, Terminated): nada (D2)
    Ready,             // pronta: retângulo branco, a "ausência de cor" [A2.1]
    Running,           // periódica executando: cor sólida + "CPUk" [A2.1]
    ServerRunning,     // servidor atendendo aperiódica(s): hachura na cor dele [B4] (D59)
    AperiodicRunning,  // aperiódica/esporádica executando: cor + borda tracejada grossa + "CPUk" [B4] (D60)
    Suspended          // suspensa: preto pontilhado [A2.1]
};

// Estilo da tarefa no instante. Só o estado "executando" muda com o tipo
// (B4 pede para distinguir quando o servidor e quando a aperiódica executam);
// pronta, suspensa e fora do sistema ficam iguais ao Projeto A para qualquer
// tipo, para não criar um segundo significado para o mesmo desenho (D61).
// A aperiódica tem o estilo próprio com ou sem servidor no sistema (D60).
inline GanttCell ganttCellOf(const Task& t) {
    switch (t.state) {
        case TaskState::Ready:     return GanttCell::Ready;
        case TaskState::Suspended: return GanttCell::Suspended;
        case TaskState::Running:
            if (isServer(t)) return GanttCell::ServerRunning;
            if (isAperiodicKind(t)) return GanttCell::AperiodicRunning;
            return GanttCell::Running;
        default:                   return GanttCell::None;
    }
}

// Ordem natural de ids, usada no eixo Y do Gantt [A2.5] e nas tabelas (D4).
// PERGUNTA EM ABERTO Q-A6: o id é sempre numérico? Padrão adotado: id é texto,
// em ordem natural (D4).
// Cada id é dividido em blocos de dígitos e de não dígitos, comparados em
// ordem: dígitos pelo valor ("T2" < "T10"), texto sem diferenciar maiúsculas
// [A3.3.2], número antes de texto, prefixo antes do id mais longo. Empate
// total ("01" e "1") é desfeito pelo texto original.
// A regra mais simples "numérica se os dois forem números, senão texto" não é
// transitiva (2 < 10, 10 < "1A", "1A" < 2) e invalidaria o std::sort.
inline bool naturalIdLess(const std::string& a, const std::string& b) {
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    auto upper = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };

    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        bool aDigit = isDigit(a[i]);
        bool bDigit = isDigit(b[j]);
        if (aDigit != bDigit) {
            return aDigit;  // bloco numérico antes de bloco de texto
        }
        // Blocos atuais: [i, endA) em 'a' e [j, endB) em 'b'.
        std::size_t endA = i, endB = j;
        while (endA < a.size() && isDigit(a[endA]) == aDigit) ++endA;
        while (endB < b.size() && isDigit(b[endB]) == bDigit) ++endB;

        if (aDigit) {
            // Compara o valor sem converter para inteiro (ids longos não
            // estouram): ignora zeros à esquerda; mais algarismos = maior.
            std::size_t startA = i, startB = j;
            while (startA + 1 < endA && a[startA] == '0') ++startA;
            while (startB + 1 < endB && b[startB] == '0') ++startB;
            std::size_t lenA = endA - startA, lenB = endB - startB;
            if (lenA != lenB) {
                return lenA < lenB;
            }
            int cmp = a.compare(startA, lenA, b, startB, lenB);
            if (cmp != 0) {
                return cmp < 0;
            }
        } else {
            std::size_t k = 0;
            while (i + k < endA && j + k < endB) {
                char ca = upper(a[i + k]), cb = upper(b[j + k]);
                if (ca != cb) {
                    return ca < cb;
                }
                ++k;
            }
            if ((endA - i) != (endB - j)) {
                return (endA - i) < (endB - j);
            }
        }
        i = endA;
        j = endB;
    }
    if (i == a.size() && j != b.size()) return true;   // 'a' é prefixo de 'b'
    if (j == b.size() && i != a.size()) return false;
    return a < b;
}

// ---------------------------------------------------------------------------
// Processador
// ---------------------------------------------------------------------------

struct CPU {
    int id = 0;            // índice 0..n-1; a interface mostra id+1 ("CPU1")
    // Tarefa em execução (índice em tasks); -1 = desligada [A1.2]. Quando um
    // servidor atende uma aperiódica, aqui fica a aperiódica, e o servidor
    // está em tasks[taskIndex].servedBy (D39): cada CPU executa uma tarefa só.
    int taskIndex = -1;
    bool on = true;        // false = desligada [A1.2]; começa true para registrar só as transições
    int quantumUsed = 0;   // ticks seguidos da tarefa atual, para algoritmos com quantum (D13)
    Tick ticksBusy = 0;    // ticks executando alguma tarefa
    Tick ticksOff = 0;     // ticks desligada, exibidos ao usuário [A1.2]
};

// ---------------------------------------------------------------------------
// Estado de um instante (histórico e Gantt)
// ---------------------------------------------------------------------------

// Eventos desenhados no Gantt no instante exato em que acontecem [A2.2]. Cada
// tipo tem um ícone distinto na legenda [RG3] (design.md §10).
enum class OccurrenceType {
    Arrival,       // ocorrência entra na fila de prontos, a cada ativação (Q5)
    Termination,   // fim de uma ocorrência (Q5)
    TaskFinished,  // fim da última ocorrência: a tarefa termina [A4.4] (10ª da
                   // periódica, a única da aperiódica, a do último instante da esporádica)
    DeadlineMiss,  // prazo absoluto atingido com execução pendente [A3.3]
    Dispatch,      // tarefa (re)começa numa CPU; só no registro, sem ícone
    Preemption,    // tarefa perdeu a CPU para outra mais prioritária
    Migration,     // tarefa voltou a executar em CPU diferente da última (D10)
    TieBreakDraw,  // escolha decidida por sorteio [A4.3]
    CpuOn,         // CPU religada [A1.2]
    CpuOff,        // CPU desligada por falta de tarefa [A1.2]
    ManualEdit,    // edição manual neste instante [A1.5.2] (D15)
    // Eventos dos servidores [RG3, B2.1] (D65). Na PS e no DS a capacidade
    // volta na ativação, que já tem o ícone de chegada; no SS ela volta fora
    // da ativação (R9), e sem um ícone próprio esse instante não apareceria.
    BudgetExhausted,   // a capacidade do PS/DS/SS chegou a 0 ao executar aperiódicas (R7, R8)
    BudgetReplenished  // reposição da capacidade do SS: início do intervalo ativo + T_s (R9)
};

// Um evento do instante. Não tem campo de tempo: fica guardado no snapshot do
// próprio instante.
struct Occurrence {
    OccurrenceType type = OccurrenceType::Arrival;
    int taskIndex = -1;   // tarefa envolvida (índice em tasks); -1 = nenhuma
    int cpuIndex = -1;    // CPU envolvida (índice em cpus); -1 = nenhuma
    std::string note;     // detalhe para o registro e a dica (ex.: "enfileirada")
};

// Estado completo do sistema em um instante; o histórico é um vetor destes
// [A1.5.2]. Algoritmo, quantum e semente ficam aqui porque podem mudar durante
// a simulação [A3.1] e precisam voltar junto ao retroceder (D21).
struct SystemSnapshot {
    Tick tick = 0;                          // instante já processado (D3)
    std::string algorithm = "RM";           // nome no registro de escalonadores, em maiúsculas
    int quantum = 2;                        // RM e EDF não usam (Q4, D13)
    uint64_t seed = 1;                      // semente do sorteio sem estado (D14)
    std::vector<Task> tasks;                // índices estáveis: tarefas nunca são apagadas
    // Fila global de prontos (índices em tasks) [A1.2]: periódicas e, sem
    // servidor no sistema, também aperiódicas/esporádicas (D35).
    std::vector<int> readyQueue;
    // Fila global de aperiódicas e esporádicas prontas (índices em tasks),
    // usada só quando há servidor: separada da readyQueue para não interferir
    // nas periódicas [B1.1] (design.md §14, D34). Ordem: prazo absoluto (EDF)
    // e, em empate, ativação (FIFO) e índice; as sem prazo (NO_DEADLINE) ficam
    // no fim, em FIFO (R6). Os servidores tiram tarefas daqui no despacho; a
    // tarefa retirada sai da fila (Task::servedBy) e fica inacessível aos
    // outros servidores [B2.2] (D41). Por isso a fila só tem as livres.
    std::vector<int> aperiodicQueue;
    std::vector<CPU> cpus;                  // uma por CPU; o tamanho muda com a edição [A3.1]
    std::vector<Occurrence> occurrences;    // eventos deste instante
};

// ---------------------------------------------------------------------------
// Configuração lida do arquivo
// ---------------------------------------------------------------------------

// Configuração do sistema; os valores iniciais são os padrões [A3.2]. Resultado
// do parser e ponto de partida da simulação (initState, Simulator::load).
struct Config {
    std::string algorithm = "RM";  // chave do registro de escalonadores, em maiúsculas [A4.1]
    int quantum = 2;               // RM e EDF não usam (Q4, D13)
    int cpuCount = 1;              // 1..MAX_CPUS [RG2] (D12)
    uint64_t seed = 1;        // semente do sorteio (D14); alterável na interface
    std::vector<Task> tasks;  // campos do arquivo preenchidos; estado dinâmico no padrão
};

// Resultado da leitura do arquivo [A3.3.6]. Com algum erro, nada é carregado (D18).
struct ParseResult {
    Config config;                      // o que foi lido, com os padrões aplicados
    std::vector<std::string> errors;    // impedem o carregamento
    std::vector<std::string> warnings;  // mostrados ao usuário; não impedem o carregamento

    bool ok() const { return errors.empty(); }
};

// ---------------------------------------------------------------------------
// Edição manual [A1.5.2, A3.1, A3.4] (design.md §9)
// ---------------------------------------------------------------------------
// Cada pedido do usuário vira um Edit. O Simulator valida numa cópia; se
// aceito, aplica no instante atual antes do escalonador (D28) e recalcula o
// futuro (D15); se recusado, nada muda e EditResult traz o motivo.

// Tipos de edição; as regras de validação estão na tabela do design.md §9.
// Não há edição que ponha a tarefa em Running ou Ready: quem executa é decidido
// pelo escalonador.
enum class EditKind {
    // Estado da tarefa
    SetRemaining,  // tempo restante da ocorrência corrente (1..duração)
    Suspend,       // Ready/Running/Dormant -> Suspended (libera a CPU)
    Resume,        // Suspended -> Ready (com ocorrência pendente) ou Dormant
    ForceFinish,   // encerra a tarefa agora (Terminated)
    Remove,        // retira a tarefa da simulação (Terminated; o índice continua)
    ActivateNow,   // Dormant periódica: cria a próxima ocorrência neste instante
    // Características da tarefa (valem para as próximas ocorrências)
    SetArrival,    // só antes do ingresso; novo valor >= instante atual
    SetDuration,
    SetPeriod,
    SetDeadline,   // recalcula também o prazo absoluto das ocorrências pendentes
    SetColor,      // RRGGBB; recusada se repetida, quase preta ou quase branca (D17)
    // Sistema
    SetAlgorithm,  // qualquer nome do registro de escalonadores [A3.1]
    SetCpuCount,   // 1..MAX_CPUS; ao reduzir, tarefas das CPUs removidas voltam a Ready
    SetQuantum,
    SetSeed,       // semente do sorteio (D14)
    AddTask        // nova tarefa (newTask), validada como uma linha do arquivo
};

// Pedido de edição. Cada tipo lê só os campos de que precisa.
struct Edit {
    EditKind kind = EditKind::SetRemaining;
    int taskIndex = -1;    // tarefa alvo (índice em tasks); -1 = edição do sistema
    long long value = 0;   // valor numérico (tempo, nº de CPUs, quantum, semente)
    std::string text;      // valor textual (cor, nome do algoritmo)
    Task newTask;          // tarefa completa, só para AddTask
};

// Resposta a uma edição [A3.4]: se recusada, 'message' explica o motivo.
struct EditResult {
    bool ok = false;
    std::string message;
};
