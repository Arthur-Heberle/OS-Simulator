// =============================================================================
// Scheduler.h — Algoritmos de escalonamento e o registro deles (design.md §7).
//
// Um algoritmo é só a política: recebe o estado e devolve as candidatas em
// ordem de prioridade, agrupando as que continuam empatadas depois dos
// critérios (1) a (4) do A4.3. O mecanismo (escolher CPUs, sortear pelo
// critério (5), mudar estados) fica no Simulator. Assim um algoritmo novo é
// uma função-chave e uma entrada no registro, sem mudar o motor [A4.2].
//
// Etapa B3: o teste de escalonabilidade (admit) também fica aqui, porque o
// teto de utilização depende do algoritmo (R10). É uma função pura sobre a
// utilização do conjunto já aceito: o parser a chama na carga, tarefa a
// tarefa, e o Simulator no AddTask (D49–D58).
//
// Requisitos: A4, A4.1, A4.2, A4.3, B3. Decisões: D14, D49–D58, design.md §7.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "Model.h"

// Índices de tarefas (em SystemSnapshot::tasks) agrupados por prioridade, do
// grupo mais prioritário ao menos. Tarefas do mesmo grupo continuam empatadas
// após os critérios (1) a (4) do A4.3; o sorteio (5) é feito pelo Simulator.
using PriorityGroups = std::vector<std::vector<int>>;

// Algoritmo de escalonamento: só decide a ordem de prioridade; não altera o
// estado e não conhece as CPUs [A4.2].
using SchedulerFn = PriorityGroups (*)(const SystemSnapshot&);

PriorityGroups scheduleRM (const SystemSnapshot& s);   // RM: menor período primeiro (prioridade fixa)
PriorityGroups scheduleEDF(const SystemSnapshot& s);   // EDF: menor prazo absoluto primeiro (prioridade dinâmica)

// Chave de prioridade de uma tarefa (menor = mais prioritária). É o que muda
// entre RM, EDF e um algoritmo novo.
using KeyFn = Tick (*)(const Task&);

// Ordena as candidatas pela chave e pelos critérios (1) a (4) do A4.3 e agrupa
// as empatadas. Público para que um algoritmo novo (ex.: o FIFO de tests.cpp)
// seja apenas uma função-chave.
PriorityGroups orderAndGroup(const SystemSnapshot& s, KeyFn key);

// --- Registro de algoritmos [A4.2] ------------------------------------------
// Nome usado no arquivo de configuração (em maiúsculas) -> função. RM e EDF já
// vêm registrados.
void registerScheduler(const std::string& name, SchedulerFn fn);

// Procura pelo nome sem diferenciar maiúsculas [A3.3.2]; nullptr se não existe.
SchedulerFn findScheduler(const std::string& name);

// Nomes registrados, em ordem alfabética (mensagem de erro do parser e lista
// de algoritmos da Tela 5).
std::vector<std::string> schedulerNames();

// Sorteio do critério (5) do A4.3 sem estado (D14): hash splitmix64 de
// (semente, instante, tarefa). Os mesmos dados dão o mesmo resultado, então
// retroceder, avançar e recalcular após uma edição repetem o sorteio, e o
// snapshot só precisa guardar a semente.
uint64_t tieHash(uint64_t seed, Tick now, int taskIndex);

// --- Teste de escalonabilidade [B3] (D49–D58) --------------------------------
// Resposta do professor (R10): "Considerar o nr de CPUs como multiplicador do
// teto do uso do processador do algoritmo". Com m CPUs: EDF, U <= m; RM,
// U <= m * n(2^(1/n) - 1) (Liu & Layland, capítulo §2.4.1).

// Utilização de um conjunto de tarefas, do jeito que o teste a conta (D50):
//  - periódica: C/T;
//  - servidor PS/DS/SS: C_s/T_s (capacidade/período, capítulo p. 51 e 55);
//  - BS: não entra (R3: a garantia é só da carga periódica, capítulo p. 50);
//  - esporádica: com servidor no conjunto, não entra (é atendida pela
//    capacidade dos servidores, B1.1); sem servidor, concorre direto (R1) e
//    entra como C/|periodo| (intervalo mínimo, capítulo p. 21);
//  - aperiódica: não entra (Q-B11, D51).
// As esporádicas ficam numa soma separada porque um servidor que entra depois
// tira a parcela delas: assim cada tarefa nova custa O(1), mesmo num arquivo
// com 100 000 tarefas. O DS também tem uma soma própria: no RM o capítulo
// (p. 53) diz que o efeito dele "não é captado pelo teste do RM" e usa a
// eq. [19], U_P <= ln((U_DS + 2)/(2·U_DS + 1)), em que o DS fica no teto e
// não em U (D68). No EDF ele conta como periódica comum (R4).
struct Utilization {
    double fixedSum = 0;      // periódicas e PS/DS/SS: sempre contam
    int fixedCount = 0;
    double sporadicSum = 0;   // esporádicas: só contam se não houver servidor
    int sporadicCount = 0;
    double dsSum = 0;         // parte de fixedSum que vem de Deferrable Servers
    int dsCount = 0;
    bool serverPresent = false;  // algum servidor (BS incluído) no conjunto

    void add(const Task& t);                 // inclui a tarefa no conjunto
    double total() const;                    // U = soma das parcelas que contam
    int count() const;                       // n: quantas tarefas entram em U (D52)
    // U comparado com o teto: total(), menos os DS no RM com DS (eq. [19]).
    double load(const std::string& algorithm) const;
    // Teto do teste para este conjunto (R10, D53, D68): utilizationCeiling,
    // ou m·ln((U_DS + 2)/(2·U_DS + 1)) no RM com DS.
    double ceiling(const std::string& algorithm, int cpuCount) const;
};

// Utilização das tarefas que ainda ocupam o sistema: simuladas (não ignoradas)
// e não terminadas (D54). Usada no AddTask e no painel de utilização.
Utilization systemUtilization(const std::vector<Task>& tasks);

// Teto de U para o algoritmo com m CPUs e n tarefas em U (R10, D53). RM:
// m * n(2^(1/n) - 1); EDF e qualquer outro algoritmo do registro (ex.: o FIFO
// dos testes): m.
double utilizationCeiling(const std::string& algorithm, int cpuCount, int n);

// Resultado do teste para uma tarefa: aceita ou recusada, e a mensagem com
// os números (U antes, U com a tarefa, teto, algoritmo, m e n) [A5].
struct Admission {
    bool accepted = true;
    std::string message;
};

// Teste de escalonabilidade [B3]: a tarefa 'candidate' entra no conjunto
// 'accepted' (o que já foi aceito) se, com ela, U não passar do teto, ou se
// ela não piorar o sistema (D49, D55, D68). Função pura: não altera nada.
Admission admit(const std::string& algorithm, int cpuCount, const Utilization& accepted,
                const Task& candidate);
