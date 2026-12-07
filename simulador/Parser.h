// =============================================================================
// Parser.h — Leitura do arquivo de configuração (texto -> Config) e escrita
// no mesmo formato (Config -> texto).
//
// Formato [A3.3]:
//     algoritmo_escalonamento;quantum;qtde_cpus
//     id;cor;ingresso;duracao;periodo;prazo;lista_eventos
// parseConfig devolve a Config com os padrões aplicados [A3.2] e todos os
// erros e avisos encontrados, cada um com linha, campo, valor e motivo
// [A3.3.6].
//
// O parser recebe o texto, não o caminho (D29): a interface abre o arquivo com
// QFile, que aceita qualquer caminho [A3.3.4], e os testes passam strings.
// Erro (nada é carregado) só quando não existe padrão possível; nos demais
// casos o item recebe um padrão ou é ignorado, com aviso (D18), para que um
// arquivo válido nunca falhe [A3.3.7]. Severidade e texto de cada mensagem
// ficam na tabela MESSAGES.
//
// Projeto B (Etapa B1): período 0 = tarefa aperiódica [B1.2]; período
// negativo = tarefa esporádica [B1.3], com os instantes em lista_eventos e a
// verificação do intervalo mínimo entre eles: a esporádica que o viola fica
// carregada, mas fora da simulação, com aviso (D70). No Projeto A o período
// negativo era erro (Q10: "no A é erro, no B tem suas particularidades").
//
// Etapa B3: na carga, cada tarefa passa, na ordem do arquivo, pelo teste de
// escalonabilidade (admit, Scheduler.h). A recusada não é erro: o arquivo
// carrega e ela fica fora da simulação, com aviso e motivo (D49, D57).
//
// Requisitos: A3.2, A3.3, A3.3.1–A3.3.7, A4.1, A5, B1.2, B1.3, B2, B2.1, B3.
// Decisões: D4, D8, D12, D17, D18, D29, D30, D31–D35, D37, D42, D49, D57, D58, D70;
// respostas Q10 e
// Q12 e resposta do professor no canal da turma (26/11/2026) sobre
// aperiódicas sem servidor.
// =============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "Model.h"

// ---------------------------------------------------------------------------
// Limites
// ---------------------------------------------------------------------------
// Os algoritmos aceitos vêm do registro de escalonadores (Scheduler.h), então
// um algoritmo novo não exige mudança no parser [A4.2].

inline constexpr int MAX_QUANTUM = 1000000;
// Maior número aceito nos campos da tarefa (10^9): mantém os instantes
// calculados (ingresso + 10 períodos) longe do limite de Tick (design.md §8).
inline constexpr Tick MAX_FIELD_VALUE = 1000000000;

// ---------------------------------------------------------------------------
// Mensagens
// ---------------------------------------------------------------------------

enum class Severity { Error, Warning };

enum class MsgCode {
    // Erros: não há padrão possível; o arquivo inteiro não é carregado (D18)
    EmptyFile,
    InternalError,
    TooFewLines,
    UnknownAlgorithm,
    SystemInvalidValue,
    TaskMissingField,
    TaskInvalidValue,
    TaskDuplicateId,
    InvalidColor,
    SporadicInvalidInstant,

    // Avisos: o item recebe um valor padrão ou é ignorado, e o arquivo carrega
    NoValidTasks,
    AperiodicDirect,
    AperiodicWaitServer,
    ServerRecognized,
    ServerBackground,
    SporadicUnsorted,
    SporadicEmpty,
    SporadicMinInterval,
    SporadicIgnored,
    SporadicDefaultDeadline,
    TaskRefused,
    ConvertedEncoding,
    SystemMissingValue,
    AutoColor,
    DuplicateColor,
    DarkColor,
    LightColor,
    DefaultDeadline,
    DeadlineAfterPeriod,
    DurationAfterPeriod,
    EventsStored,
    ExtraFields,
};

struct MessageInfo {
    Severity severity;
    std::string_view text;  // cada "{}" é trocado pelo próximo argumento
};

// Textos mostrados ao usuário, sempre com o motivo [A3.3.6, A5].
inline const std::map<MsgCode, MessageInfo> MESSAGES = {
    {MsgCode::EmptyFile,
     {Severity::Error, "O arquivo de configuração está vazio."}},
    {MsgCode::InternalError,
     {Severity::Error, "Não foi possível ler o arquivo (falha interna: {}). Nada foi carregado."}},
    {MsgCode::TooFewLines,
     {Severity::Error, "O arquivo precisa ter ao menos 2 linhas: a 1ª com 'algoritmo;quantum;qtde_cpus' e, a partir da 2ª, uma tarefa por linha."}},
    {MsgCode::UnknownAlgorithm,
     {Severity::Error, "Linha {}: algoritmo de escalonamento desconhecido '{}'. Algoritmos disponíveis: {}."}},
    {MsgCode::SystemInvalidValue,
     {Severity::Error, "Linha {}: valor inválido '{}' para '{}' (esperado um número inteiro entre {} e {})."}},
    {MsgCode::TaskMissingField,
     {Severity::Error, "Linha {}: a tarefa não pode ser adicionada. Motivo: o campo '{}' está ausente."}},
    {MsgCode::TaskInvalidValue,
     {Severity::Error, "Linha {}: a tarefa não pode ser adicionada. Motivo: o campo '{}' tem o valor inválido '{}' ({})."}},
    {MsgCode::TaskDuplicateId,
     {Severity::Error, "Linha {}: a tarefa não pode ser adicionada. Motivo: o id '{}' já é usado na linha {} (maiúsculas e minúsculas contam como iguais)."}},
    {MsgCode::InvalidColor,
     {Severity::Error, "Linha {}: a tarefa não pode ser adicionada. Motivo: a cor '{}' não está no formato RRGGBB hexadecimal (ex.: F0E0D0)."}},
    // Esporádica [B1.3] (D31): a lista é "instante01,instante02,...", com
    // instantes relativos ao ingresso.
    {MsgCode::SporadicInvalidInstant,
     {Severity::Error, "Linha {}: a tarefa não pode ser adicionada. Motivo: o campo 'lista_eventos' da tarefa esporádica '{}' tem o instante inválido '{}' (cada instante deve ser um número inteiro entre 0 e {}, relativo ao ingresso, e os instantes são separados por vírgula, ex.: 0,5,12)."}},

    {MsgCode::NoValidTasks,
     {Severity::Warning, "Nenhuma tarefa para simular: todas as tarefas do arquivo foram ignoradas (o motivo de cada uma está no aviso da sua linha). A simulação termina no instante 0."}},
    // Sem servidor: concorrem direto com as periódicas (resposta do professor
    // no canal da turma, 26/11/2026) (D35). Aviso só informativo.
    {MsgCode::AperiodicDirect,
     {Severity::Warning, "O arquivo tem {} tarefa(s) aperiódica(s)/esporádica(s) e nenhum servidor (BSxx, PSxx, DSxx ou SSxx): elas concorrem pela CPU diretamente com as periódicas, na mesma fila de prontos. No RM, a esporádica tem a prioridade do intervalo mínimo |periodo| e a aperiódica, a do prazo relativo (sem prazo = menor prioridade)."}},
    // Com servidor: esperam na fila de aperiódicas [B1.1, B2.2] (D34, D38).
    {MsgCode::AperiodicWaitServer,
     {Severity::Warning, "O arquivo tem {} tarefa(s) aperiódica(s)/esporádica(s) e servidor(es) ({}): elas esperam na fila de aperiódicas e são executadas pelos servidores, sem disputar a CPU com as periódicas."}},
    // Servidor reconhecido pelo id [B2] (D37): o usuário vê como os campos
    // foram lidos [B2.1].
    {MsgCode::ServerRecognized,
     {Severity::Warning, "Linha {}: a tarefa '{}' é um servidor ({}): capacidade {} (campo duracao) e período {}; ele executa as tarefas aperiódicas/esporádicas e é escalonado como uma tarefa periódica."}},
    // BS do capítulo (resposta do professor: seguir o capítulo) (R3, D42).
    {MsgCode::ServerBackground,
     {Severity::Warning, "Linha {}: a tarefa '{}' é um Background Server. Como no capítulo, ele não tem capacidade nem período: executa as aperiódicas/esporádicas só nas CPUs que nenhuma outra tarefa usa (prioridade abaixo de todas). Os campos duracao, periodo e prazo dele não limitam nada."}},
    {MsgCode::SporadicUnsorted,
     {Severity::Warning, "Linha {}: os instantes da tarefa esporádica '{}' não estavam em ordem crescente e foram ordenados: {}."}},
    {MsgCode::SporadicEmpty,
     {Severity::Warning, "Linha {}: a tarefa esporádica '{}' (período negativo) não tem instantes no campo 'lista_eventos' (formato: instante01,instante02,...). Sem instantes ela nunca seria ativada, então será ignorada."}},
    // Verificação do tempo mínimo [B1.3] (D70): cada violação é listada e a
    // tarefa fica carregada, mas fora da simulação (SporadicIgnored). Não é
    // erro do arquivo, para o resto do arquivo carregar [A3.3.7].
    {MsgCode::SporadicMinInterval,
     {Severity::Warning, "Linha {}: no campo 'lista_eventos' da tarefa esporádica '{}', os instantes {} e {} estão a {} tick(s) um do outro, menos que o intervalo mínimo |periodo| = {} entre duas ocorrências consecutivas (B1.3)."}},
    {MsgCode::SporadicIgnored,
     {Severity::Warning, "Linha {}: a tarefa esporádica '{}' viola a propriedade de tempo mínimo entre ocorrências, então fica carregada, mas fora da simulação; as demais tarefas seguem. Corrija os instantes ou o |periodo| para simulá-la."}},
    {MsgCode::SporadicDefaultDeadline,
     {Severity::Warning, "Linha {}: prazo da tarefa esporádica '{}' não informado (ou 0). Usando o intervalo mínimo |periodo| ({})."}},
    // Teste de escalonabilidade [B3] (D49, D57): recusa não é erro do arquivo
    // (A3.3.7); o segundo argumento já traz U antes, U com a tarefa e o teto.
    {MsgCode::TaskRefused,
     {Severity::Warning, "Linha {}: {} Ela fica carregada, mas fora da simulação; as demais tarefas seguem."}},
    {MsgCode::ConvertedEncoding,
     {Severity::Warning, "O arquivo está em {} e foi convertido para UTF-8."}},
    {MsgCode::SystemMissingValue,
     {Severity::Warning, "Linha {}: '{}' não informado. Usando o padrão '{}'."}},
    {MsgCode::AutoColor,
     {Severity::Warning, "Linha {}: a tarefa '{}' não tem cor. Usando '{}'."}},
    {MsgCode::DuplicateColor,
     {Severity::Warning, "Linha {}: a cor '{}' da tarefa '{}' já é usada na linha {}. Usando '{}' no lugar (cada tarefa precisa de uma cor diferente)."}},
    {MsgCode::DarkColor,
     {Severity::Warning, "Linha {}: a cor '{}' da tarefa '{}' é escura demais (o preto indica tarefa suspensa no gráfico). Usando '{}' no lugar."}},
    {MsgCode::LightColor,
     {Severity::Warning, "Linha {}: a cor '{}' da tarefa '{}' é clara demais (no gráfico, a ausência de cor indica tarefa pronta). Usando '{}' no lugar."}},
    {MsgCode::DefaultDeadline,
     {Severity::Warning, "Linha {}: prazo da tarefa '{}' não informado (ou 0). Usando o período ({})."}},
    {MsgCode::DeadlineAfterPeriod,
     {Severity::Warning, "Linha {}: o prazo ({}) da tarefa '{}' é maior que o período ({})."}},
    {MsgCode::DurationAfterPeriod,
     {Severity::Warning, "Linha {}: a duração ({}) da tarefa '{}' é maior que o período ({}): as ocorrências vão se acumular e perder prazos."}},
    {MsgCode::EventsStored,
     {Severity::Warning, "Linha {}: a lista de eventos da tarefa '{}' foi guardada, mas nesta versão só os instantes das tarefas esporádicas são interpretados."}},
    {MsgCode::ExtraFields,
     {Severity::Warning, "Linha {}: campos a mais foram ignorados."}},
};

// ---------------------------------------------------------------------------
// Funções públicas (Config e ParseResult estão em Model.h)
// ---------------------------------------------------------------------------

namespace parser {
    // Lê o conteúdo do arquivo de configuração e aplica, tarefa a tarefa, o
    // teste de escalonabilidade [B3]. É o que a interface usa ao carregar um
    // arquivo. Nunca lança exceção: falhas internas viram a mensagem
    // InternalError.
    ParseResult parseConfig(const std::string& text);

    // Mesma leitura, sem o teste de escalonabilidade (D58). Uso interno: o
    // AddTask valida os campos da tarefa nova com ela (o teste dele é feito
    // contra o estado atual da simulação, não contra o arquivo remontado), e
    // os testes montam com ela os cenários que perdem prazo de propósito
    // (ex.: G2). O usuário não tem como pular o teste.
    ParseResult readConfig(const std::string& text);

    // Texto de um arquivo de configuração a partir de uma Config, usado em
    // "Salvar configuração" [A3.1]. parseConfig(serializeConfig(c)) reproduz c
    // (teste P14). A semente do sorteio não faz parte do formato.
    std::string serializeConfig(const Config& config);

    // Regras de cor (D17), compartilhadas com a edição manual (SetColor).
    // normalizeColor aceita "#ff0000" ou "FF0000", grava "FF0000" em 'out' e
    // devolve false se o texto não for RRGGBB hexadecimal.
    bool normalizeColor(const std::string& raw, std::string& out);
    bool isTooDarkColor(const std::string& color);   // quase preta (preto = suspensa, A2.1)
    bool isTooLightColor(const std::string& color);  // quase branca (pareceria "pronta", A2.1)
}