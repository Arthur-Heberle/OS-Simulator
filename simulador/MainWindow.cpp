// =============================================================================
// MainWindow.cpp — Tela 1 (janela principal). Contrato e requisitos (A e B) em MainWindow.h.
// Os comentários "[TELA x / Ey] origem: ..." numeram cada elemento visual e
// indicam de onde vem a informação exibida (base do PDF das telas).
// =============================================================================

#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX  // impede que windows.h defina as macros min/max
#endif
#include <windows.h>  // GlobalMemoryStatusEx
#endif

#include "Dialogs.h"
#include "Parser.h"

namespace {

// std::string (UTF-8) -> QString.
QString qs(const std::string& text) { return QString::fromStdString(text); }

// Estado da tarefa em português (tabela, detalhe).
QString stateName(TaskState state) {
    switch (state) {
        case TaskState::NotArrived: return QStringLiteral("Ainda não chegou");
        case TaskState::Ready:      return QStringLiteral("Pronta");
        case TaskState::Running:    return QStringLiteral("Executando");
        case TaskState::Dormant:    return QStringLiteral("Dormente");
        case TaskState::Suspended:  return QStringLiteral("Suspensa");
        case TaskState::Terminated: return QStringLiteral("Terminada");
    }
    return QString();
}

// Motivo de uma falha de QFile em português; errorString() vem no idioma do
// sistema operacional [A5].
QString fileErrorText(const QFile& file, bool writing) {
    if (QFileInfo(file.fileName()).isDir()) return QStringLiteral("o caminho é uma pasta, não um arquivo");
    switch (file.error()) {
        case QFileDevice::OpenError:
            if (writing) return QStringLiteral("pasta inexistente ou sem permissão de escrita");
            return file.exists() ? QStringLiteral("sem permissão de leitura ou arquivo em uso por outro programa")
                                 : QStringLiteral("o arquivo não existe");
        case QFileDevice::ReadError:        return QStringLiteral("falha de leitura (o disco ou pendrive foi removido?)");
        case QFileDevice::WriteError:       return QStringLiteral("falha de escrita (disco cheio ou protegido)");
        case QFileDevice::PermissionsError: return QStringLiteral("sem permissão de acesso");
        default:                            return QStringLiteral("falha do sistema de arquivos");
    }
}

// Lista de IDs de tarefas, em ordem natural (D4), já escapada para HTML: o
// painel de estado é rich text, e o id pode ter qualquer caractere, inclusive
// '<' e '&' (D73).
QString idList(const SystemSnapshot& s, std::vector<int> indices) {
    if (indices.empty()) return QStringLiteral("—");
    QStringList ids;
    for (int i : indices) ids << qs(s.tasks[i].id).toHtmlEscaped();
    return ids.join(QStringLiteral(", "));
}

// Prazo absoluto da ocorrência para exibir: "sem prazo" na aperiódica sem
// prazo (NO_DEADLINE, D32), em vez do maior número de 64 bits.
QString deadlineText(const Job& job) {
    return job.absDeadline == NO_DEADLINE ? QStringLiteral("sem prazo") : QString::number(job.absDeadline);
}

}  // namespace

// -----------------------------------------------------------------------------
// Construção da janela
// -----------------------------------------------------------------------------

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    timer_ = new QTimer(this);  // play: um passo a cada 'velocidade' ms
    connect(timer_, &QTimer::timeout, this, [this]() { stepForward(); });
    buildUi();
    refreshAll();
    resize(1400, 860);
}

// Cria ações, barras, Gantt, painéis e registro, e liga os sinais.
void MainWindow::buildUi() {
    setWindowTitle(QStringLiteral("Simulador de SO multitarefa — RM / EDF"));

    // [TELA 1 / E1.4] Gráfico de Gantt (tarefas + CPUs + legenda fixa).
    // origem: Simulator::history()[0 .. cursor] desenhado por GanttRenderer (A2.1–A2.5).
    gantt_ = new GanttWidget;
    setCentralWidget(gantt_);

    // --- Ações (menus, barra e atalhos) ------------------------------------
    auto action = [this](const QString& text, const QKeySequence& key, auto slot) {
        auto* a = new QAction(text, this);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    openAct_ = action(QStringLiteral("Abrir configuração…"), QKeySequence::Open, [this]() { openDialog(); });
    saveAct_ = action(QStringLiteral("Salvar configuração…"), QKeySequence::Save, [this]() { saveConfigDialog(); });
    exportAct_ = action(QStringLiteral("Exportar imagem (PNG + SVG)…"), QKeySequence(QStringLiteral("Ctrl+E")), [this]() { exportDialog(); });
    auto* quitAct = action(QStringLiteral("Sair"), QKeySequence::Quit, [this]() { close(); });
    resetAct_ = action(QStringLiteral("Reiniciar"), QKeySequence(QStringLiteral("Ctrl+R")), [this]() { resetSimulation(); });
    // Botões só com texto: símbolos como setas dependem da fonte instalada.
    backAct_ = action(QStringLiteral("Retroceder"), QKeySequence(QStringLiteral("Ctrl+Left")), [this]() { stepBack(); });
    forwardAct_ = action(QStringLiteral("Avançar"), QKeySequence(QStringLiteral("Ctrl+Right")), [this]() { stepForward(); });
    playAct_ = action(QStringLiteral("Play"), QKeySequence(QStringLiteral("F6")), [this]() { togglePlay(); });
    endAct_ = action(QStringLiteral("Executar até o fim"), QKeySequence(QStringLiteral("F5")), [this]() { runToEnd(); });
    goAct_ = action(QStringLiteral("Ir"), QKeySequence(), [this]() { jumpToTick(goTo_->value()); });
    newTaskAct_ = action(QStringLiteral("Nova tarefa…"), QKeySequence::New, [this]() { newTaskDialog(); });
    systemAct_ = action(QStringLiteral("Configurações do sistema…"), QKeySequence(), [this]() { systemDialog(); });
    zoomInAct_ = action(QStringLiteral("Zoom +"), QKeySequence::ZoomIn, [this]() { gantt_->zoomIn(); });
    zoomOutAct_ = action(QStringLiteral("Zoom -"), QKeySequence::ZoomOut, [this]() { gantt_->zoomOut(); });

    // [TELA 1 / E1.1] Menus Arquivo, Simulação e Ajuda.
    QMenu* file = menuBar()->addMenu(QStringLiteral("&Arquivo"));
    file->addAction(openAct_);
    file->addAction(saveAct_);
    file->addAction(exportAct_);
    file->addSeparator();
    file->addAction(quitAct);
    QMenu* simulation = menuBar()->addMenu(QStringLiteral("&Simulação"));
    for (QAction* a : {resetAct_, backAct_, forwardAct_, playAct_, endAct_}) simulation->addAction(a);
    simulation->addSeparator();
    simulation->addAction(newTaskAct_);
    simulation->addAction(systemAct_);
    QMenu* help = menuBar()->addMenu(QStringLiteral("A&juda"));
    help->addAction(QStringLiteral("Sobre"), this, [this]() {
        showMessage(false, QStringLiteral("Sobre"),
                    QStringLiteral("Simulador de SO multitarefa preemptivo de tempo compartilhado (Projeto A).\n"
                                   "Escalonadores RM e EDF, N CPUs com fila global, Gantt, passo a passo com "
                                   "retroceder/avançar e edição manual.\nUTFPR — Sistemas Operacionais."));
    });

    // [TELA 1 / E1.2] Barra de controle da simulação.
    auto* bar = addToolBar(QStringLiteral("Simulação"));
    bar->setMovable(false);
    bar->addAction(openAct_);
    bar->addSeparator();
    bar->addAction(resetAct_);
    bar->addAction(backAct_);
    bar->addAction(forwardAct_);
    bar->addAction(playAct_);
    bar->addAction(endAct_);
    // Segunda linha da barra, com os ajustes: tudo numa linha não cabe em telas
    // de ~1400 px.
    addToolBarBreak();
    bar = addToolBar(QStringLiteral("Ajustes"));
    bar->setMovable(false);
    // [TELA 1 / E1.2a] Ir para o instante N (A1.5.2). origem: valor digitado.
    bar->addWidget(new QLabel(QStringLiteral(" Ir para o instante: ")));
    goTo_ = new QSpinBox;
    goTo_->setRange(0, 2000000000);
    bar->addWidget(goTo_);
    bar->addAction(goAct_);
    bar->addSeparator();
    // [TELA 1 / E1.2b] Velocidade do play (ms por passo). origem: valor escolhido.
    bar->addWidget(new QLabel(QStringLiteral(" Velocidade: ")));
    speed_ = new QSpinBox;
    speed_->setRange(20, 5000);
    speed_->setValue(300);
    speed_->setSuffix(QStringLiteral(" ms/passo"));
    connect(speed_, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int ms) { timer_->setInterval(ms); });
    bar->addWidget(speed_);
    bar->addSeparator();
    // [TELA 1 / E1.2c] Modo de execução (A1.5): passo a passo ou completo.
    bar->addWidget(new QLabel(QStringLiteral(" Modo: ")));
    mode_ = new QComboBox;
    mode_->addItems({QStringLiteral("Passo a passo"), QStringLiteral("Completo (só o resultado final)")});
    connect(mode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int i) { setCompleteMode(i == 1); });
    bar->addWidget(mode_);
    bar->addSeparator();
    // [TELA 1 / E1.2d] Zoom do Gantt e exportação das imagens (A2.4).
    // origem: GanttOptions::tickWidth; histórico inteiro do Simulator.
    bar->addAction(zoomOutAct_);
    bar->addAction(zoomInAct_);
    bar->addAction(exportAct_);

    // [TELA 1 / E1.3] Relógio global na barra de status (A1.1, A1.5.2). origem: Simulator::current().tick.
    clock_ = new QLabel;
    statusBar()->addPermanentWidget(clock_);

    // [TELA 1 / E1.6] Estado do sistema (dock à direita).
    state_ = new QTextBrowser;
    auto* stateDock = new QDockWidget(QStringLiteral("Estado do sistema"), this);
    stateDock->setWidget(state_);
    stateDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::RightDockWidgetArea, stateDock);

    // [TELA 1 / E1.7] Tabela de TCBs (A1.3, A1.5.1) + [E1.8] detalhe + [E1.9] ações da tarefa.
    auto* tasksPanel = new QWidget;
    auto* tasksLayout = new QVBoxLayout(tasksPanel);
    table_ = new QTableWidget;
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->setVisible(false);
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this]() { refreshDetail(); refreshActions(); });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int, int) { editTaskDialog(); });
    tasksLayout->addWidget(table_, 3);
    detail_ = new QLabel(QStringLiteral("Selecione uma tarefa na tabela."));
    detail_->setWordWrap(true);
    detail_->setTextFormat(Qt::RichText);
    detail_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    tasksLayout->addWidget(detail_, 1);
    auto* buttons = new QHBoxLayout;
    auto button = [&](const QString& text, auto slot) {
        auto* b = new QPushButton(text);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
        return b;
    };
    suspendBtn_ = button(QStringLiteral("Suspender"), [this]() { taskAction(EditKind::Suspend); });
    resumeBtn_ = button(QStringLiteral("Retomar"), [this]() { taskAction(EditKind::Resume); });
    activateBtn_ = button(QStringLiteral("Ativar agora"), [this]() { taskAction(EditKind::ActivateNow); });
    finishBtn_ = button(QStringLiteral("Forçar término"), [this]() { taskAction(EditKind::ForceFinish); });
    removeBtn_ = button(QStringLiteral("Remover"), [this]() { taskAction(EditKind::Remove); });
    editBtn_ = button(QStringLiteral("Editar parâmetros…"), [this]() { editTaskDialog(); });
    tasksLayout->addLayout(buttons);
    auto* tasksDock = new QDockWidget(QStringLiteral("Tarefas (TCB)"), this);
    tasksDock->setWidget(tasksPanel);
    tasksDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::RightDockWidgetArea, tasksDock);
    splitDockWidget(stateDock, tasksDock, Qt::Vertical);

    // [TELA 1 / E1.10] Registro de eventos, avisos e erros (dock inferior).
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(5000);  // limita a memória em simulações longas
    auto* logDock = new QDockWidget(QStringLiteral("Registro (ocorrências, edições, avisos e erros)"), this);
    logDock->setWidget(log_);
    logDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::BottomDockWidgetArea, logDock);
    resizeDocks({stateDock, tasksDock}, {300, 420}, Qt::Vertical);
    resizeDocks({stateDock}, {560}, Qt::Horizontal);
    resizeDocks({logDock}, {140}, Qt::Vertical);
}

// -----------------------------------------------------------------------------
// Arquivo de configuração (A3.3.4, A3.3.6, A3.3.7)
// -----------------------------------------------------------------------------

std::size_t MainWindow::historyMemoryBudget() {
    // Metade da memória física livre: a outra metade fica para o sistema, a
    // exportação da imagem e o resto do programa.
    constexpr std::size_t minimum = std::size_t(256) << 20;
#ifdef _WIN32
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        return std::max(minimum, static_cast<std::size_t>(status.ullAvailPhys / 2));
    }
#endif
    return DEFAULT_MAX_HISTORY_BYTES;
}

bool MainWindow::readConfigFile(const QString& path, std::string& text, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Não foi possível abrir \"%1\": %2.").arg(QDir::toNativeSeparators(path), fileErrorText(file, false));
        return false;
    }
    const QByteArray bytes = file.readAll();  // bytes sem conversão: o parser trata codificação, BOM e fins de linha (D18)
    text.assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return true;
}

void MainWindow::openDialog() {
    // Qualquer arquivo, de qualquer pasta, partição ou pendrive [A3.3.4].
    const QString start = configPath_.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                                : QFileInfo(configPath_).absolutePath();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Abrir arquivo de configuração"), start,
                                                      QStringLiteral("Arquivos de texto (*.txt);;Todos os arquivos (*)"));
    if (!path.isEmpty()) openConfigFile(path);
}

bool MainWindow::openConfigFile(const QString& path) {
    stopPlay();
    std::string text;
    QString error;
    if (!readConfigFile(path, text, &error)) {
        showMessage(true, QStringLiteral("Erro ao abrir o arquivo"), error);
        return false;
    }
    const ParseResult result = parser::parseConfig(text);

    // [TELA 2] Erros (nada é carregado) ou avisos (carrega e informa) (D18).
    if (!result.ok() || !result.warnings.empty()) {
        auto* dialog = new dialogs::LoadResultDialog(QDir::toNativeSeparators(path), result, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();  // não bloqueia a janela principal
    }
    for (const std::string& e : result.errors) log(qs(e));
    for (const std::string& w : result.warnings) log(qs(w));
    if (!result.ok()) {
        log(QStringLiteral("Arquivo \"%1\" NÃO foi carregado (%2 erro(s)).").arg(QDir::toNativeSeparators(path)).arg(result.errors.size()));
        return false;
    }
    sim_.load(result.config);
    loaded_ = true;
    configPath_ = path;
    ++timeline_;
    gantt_->setTitle(QFileInfo(path).completeBaseName());
    log(QStringLiteral("Arquivo \"%1\" carregado: %2 tarefa(s), algoritmo %3, %4 CPU(s).")
            .arg(QDir::toNativeSeparators(path)).arg(result.config.tasks.size())
            .arg(qs(result.config.algorithm)).arg(result.config.cpuCount));
    logInstant(sim_.current());
    if (completeMode_) {
        runToEnd();  // A1.5.3: no modo completo, só o resultado final
    } else {
        refreshAll();
        checkEnd();  // só aperiódicas: a simulação termina no instante 0
    }
    return true;
}

// Arquivo > Salvar configuração: grava a configuração atual, com as edições, no
// formato do arquivo, para ser reaberta depois [A3.3].
void MainWindow::saveConfigDialog() {
    if (!loaded_) return;
    const SystemSnapshot& s = sim_.current();
    Config config;
    config.algorithm = s.algorithm;
    config.quantum = s.quantum;
    config.cpuCount = static_cast<int>(s.cpus.size());
    config.seed = s.seed;
    config.tasks = s.tasks;
    const QString suggestion = QFileInfo(configPath_).absolutePath() + QStringLiteral("/") +
                               QFileInfo(configPath_).completeBaseName() + QStringLiteral("_editada.txt");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Salvar configuração"), suggestion,
                                                      QStringLiteral("Arquivos de texto (*.txt)"));
    if (path.isEmpty()) return;
    QFile file(path);
    const std::string text = parser::serializeConfig(config);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        file.write(text.data(), static_cast<qint64>(text.size())) != static_cast<qint64>(text.size())) {
        showMessage(true, QStringLiteral("Erro ao salvar"),
                    QStringLiteral("Não foi possível gravar \"%1\": %2.").arg(QDir::toNativeSeparators(path), fileErrorText(file, true)));
        return;
    }
    log(QStringLiteral("Configuração salva em \"%1\" (a semente do sorteio não faz parte do formato).").arg(QDir::toNativeSeparators(path)));
}

// -----------------------------------------------------------------------------
// Controle da simulação (A1.5)
// -----------------------------------------------------------------------------

void MainWindow::stepForward() {
    if (!loaded_) return;
    // Cada instante novo aumenta o histórico, e o play com tarefa suspensa não
    // termina sozinho: vale o mesmo teto de memória de runToEnd.
    const bool atEnd = sim_.cursor() + 1 == sim_.history().size();
    if (atEnd && !sim_.isFinished() &&
        (sim_.history().size() + 1) * estimateSnapshotBytes(sim_.current()) > historyMemoryBudget()) {
        stopPlay();
        showMessage(true, QStringLiteral("Memória insuficiente"),
                    QStringLiteral("O histórico de todos os instantes já ocupa quase toda a memória reservada para ele "
                                   "(metade da memória livre do computador). A simulação não pode avançar mais."));
        return;
    }
    if (!sim_.stepForward()) {
        stopPlay();
        statusBar()->showMessage(QStringLiteral("A simulação já terminou."), 4000);
        return;
    }
    logInstant(sim_.current());
    refreshAll();
    checkEnd();
}

// Retrocede 1 instante: só move o cursor do histórico e o relógio acompanha [A1.5.2].
void MainWindow::stepBack() {
    if (!loaded_ || !sim_.stepBack()) return;
    log(QStringLiteral("Voltou para o instante %1.").arg(sim_.current().tick));
    refreshAll();
}

// Execução completa [A1.5.3]: calcula até o fim, ou até o teto de memória com a
// mensagem do motivo, e mostra o resultado.
void MainWindow::runToEnd() {
    if (!loaded_) return;
    stopPlay();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const RunSummary summary = sim_.runToEnd(NO_TICK_LIMIT, historyMemoryBudget());
    QApplication::restoreOverrideCursor();
    log(qs(summary.message));
    refreshAll();
    if (!summary.finished) {
        showMessage(false, QStringLiteral("Execução interrompida"),
                    qs(summary.message) + QStringLiteral("\n\nO gráfico até aqui pode ser gravado em Exportar imagem."));
    }
    checkEnd();
}

// Vai para o instante pedido [A1.5.2]. Se não for possível (fim da simulação ou
// memória), fica no último instante alcançado e explica o motivo [A5].
void MainWindow::jumpToTick(Tick tick) {
    if (!loaded_) return;
    stopPlay();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const RunSummary summary = sim_.jumpTo(tick, historyMemoryBudget());
    QApplication::restoreOverrideCursor();
    if (!summary.message.empty()) {
        showMessage(false, QStringLiteral("Instante não alcançado"),
                    qs(summary.message) + QStringLiteral(" O relógio está no instante %1.").arg(sim_.current().tick));
    }
    log(QStringLiteral("Foi para o instante %1.").arg(sim_.current().tick));
    refreshAll();
    checkEnd();
}

// Volta ao instante 0 (as edições feitas no instante 0 continuam valendo).
void MainWindow::resetSimulation() {
    if (!loaded_) return;
    stopPlay();
    sim_.reset();
    log(QStringLiteral("Simulação reiniciada no instante 0."));
    refreshAll();
}

// Play/Pausa: um QTimer avança um passo a cada "velocidade" ms. O timer só dá o
// ritmo da animação; o tempo simulado não depende do tempo real [A1.1].
void MainWindow::togglePlay() {
    if (timer_->isActive()) {
        stopPlay();
        return;
    }
    if (!loaded_) return;
    if (sim_.isFinished() && sim_.cursor() + 1 == sim_.history().size()) return;
    timer_->start(speed_->value());
    playAct_->setText(QStringLiteral("Pausa"));
    refreshActions();
}

// Para o play e volta o texto do botão para "Play".
void MainWindow::stopPlay() {
    if (timer_ != nullptr && timer_->isActive()) timer_->stop();
    if (playAct_ != nullptr) playAct_->setText(QStringLiteral("Play"));
    refreshActions();
}

// Alterna entre passo a passo e completo [A1.5]; ao escolher completo, executa até o fim.
void MainWindow::setCompleteMode(bool complete) {
    completeMode_ = complete;
    // Atualiza a combo sem disparar o sinal, que chamaria runToEnd de novo.
    if (mode_->currentIndex() != (complete ? 1 : 0)) {
        const QSignalBlocker block(mode_);
        mode_->setCurrentIndex(complete ? 1 : 0);
    }
    if (complete && loaded_) runToEnd();
}

// -----------------------------------------------------------------------------
// Edição manual (A1.5.2, A3.1, A3.4)
// -----------------------------------------------------------------------------

bool MainWindow::applyEdits(const std::vector<Edit>& edits, const QString& what) {
    if (!loaded_ || edits.empty()) return false;
    stopPlay();
    int applied = 0;
    for (const Edit& edit : edits) {
        const EditResult result = sim_.applyEdit(edit);
        if (!result.ok) {
            QString text = QStringLiteral("A edição \"%1\" foi recusada no instante %2:\n\n%3")
                               .arg(what).arg(sim_.current().tick).arg(qs(result.message));
            if (applied > 0) text += QStringLiteral("\n\n(%1 alteração(ões) anterior(es) desta edição já foram aplicadas.)").arg(applied);
            log(QStringLiteral("Edição recusada (%1): %2").arg(what, qs(result.message)));
            if (applied > 0) {
                ++timeline_;
                refreshAll();
            }
            showMessage(true, QStringLiteral("Edição recusada"), text);
            return false;
        }
        ++applied;
        if (!result.message.empty()) log(QStringLiteral("Aviso: ") + qs(result.message));
    }
    ++timeline_;  // nova linha do tempo (D15): o próximo fim exporta de novo
    log(QStringLiteral("Edição aplicada no instante %1: %2 (o futuro foi recalculado).").arg(sim_.current().tick).arg(what));
    refreshAll();
    checkEnd();  // a edição pode ter encerrado a simulação [A2.4]
    return true;
}

// Botões Suspender, Retomar, Ativar agora, Forçar término e Remover da tarefa
// selecionada [A3.4].
void MainWindow::taskAction(EditKind kind) {
    const int index = selectedTask();
    if (index < 0) return;
    Edit edit;
    edit.kind = kind;
    edit.taskIndex = index;
    const QString id = qs(sim_.current().tasks[index].id);
    QString what;
    switch (kind) {
        case EditKind::Suspend:     what = QStringLiteral("suspender %1").arg(id); break;
        case EditKind::Resume:      what = QStringLiteral("retomar %1").arg(id); break;
        case EditKind::ActivateNow: what = QStringLiteral("ativar %1 agora").arg(id); break;
        case EditKind::ForceFinish: what = QStringLiteral("forçar o término de %1").arg(id); break;
        case EditKind::Remove:      what = QStringLiteral("remover %1").arg(id); break;
        default:                    what = id; break;
    }
    applyEdits({edit}, what);
}

// Tela 3: edita os parâmetros da tarefa selecionada. Tarefa ignorada (D31)
// não é editável, e o motivo é informado.
void MainWindow::editTaskDialog() {
    const int index = selectedTask();
    if (index < 0 || !loaded_) return;
    stopPlay();
    const Task& task = sim_.current().tasks[index];
    if (task.ignored) {
        showMessage(true, QStringLiteral("Edição não permitida"),
                    QStringLiteral("A tarefa %1 não é simulada (%2).").arg(qs(task.id), qs(task.ignoredReason)));
        return;
    }
    dialogs::EditTaskDialog dialog(task, index, sim_.current().tick, this);
    if (dialog.exec() == QDialog::Accepted) {
        const std::vector<Edit> edits = dialog.edits();
        if (edits.empty()) return;
        applyEdits(edits, QStringLiteral("parâmetros de %1").arg(qs(task.id)));
    }
}

// Tela 4: cria uma tarefa nova no instante atual.
void MainWindow::newTaskDialog() {
    if (!loaded_) return;
    stopPlay();
    dialogs::NewTaskDialog dialog(sim_.current().tick, this);
    if (dialog.exec() == QDialog::Accepted) {
        const Edit edit = dialog.edit();
        applyEdits({edit}, QStringLiteral("nova tarefa %1").arg(qs(edit.newTask.id)));
    }
}

// Tela 5: configurações do sistema (algoritmo, quantum, CPUs, semente) e da janela
// (zoom e pasta das imagens).
void MainWindow::systemDialog() {
    if (!loaded_) return;
    stopPlay();
    dialogs::SystemDialog dialog(sim_.current(), gantt_->tickWidth(), exportFolder(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    gantt_->setTickWidth(dialog.tickWidth());
    if (QDir(dialog.exportDir()).exists()) {
        exportDir_ = dialog.exportDir();
    } else if (!dialog.exportDir().isEmpty()) {
        showMessage(true, QStringLiteral("Pasta inválida"),
                    QStringLiteral("A pasta \"%1\" não existe; a pasta das imagens não foi alterada.").arg(dialog.exportDir()));
    }
    const std::vector<Edit> edits = dialog.edits();
    if (!edits.empty()) applyEdits(edits, QStringLiteral("configurações do sistema"));
}

// -----------------------------------------------------------------------------
// Fim da simulação e exportação (A2.4, A1.5.3)
// -----------------------------------------------------------------------------

QString MainWindow::exportFolder() const {
    // Pasta escolhida (Tela 5) -> pasta do arquivo de configuração -> Documentos.
    if (!exportDir_.isEmpty() && QFileInfo(exportDir_).isDir() && QFileInfo(exportDir_).isWritable()) return exportDir_;
    const QFileInfo configDir(QFileInfo(configPath_).absolutePath());
    if (!configPath_.isEmpty() && configDir.isDir() && configDir.isWritable()) return configDir.absoluteFilePath();
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

// Arquivo > Exportar imagem: grava o Gantt de todo o histórico calculado em PNG e
// SVG, na pasta escolhida [A2.4].
void MainWindow::exportDialog() {
    if (!loaded_) return;
    stopPlay();
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Pasta para as imagens"), exportFolder());
    if (dir.isEmpty()) return;
    const QString base = QDir(dir).filePath(GanttRenderer::defaultBaseName(QFileInfo(configPath_).completeBaseName()));
    QStringList files;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = GanttRenderer::exportPng(base + QStringLiteral(".png"), sim_.history(), gantt_->options(), &error, &files) &&
                    GanttRenderer::exportSvg(base + QStringLiteral(".svg"), sim_.history(), gantt_->options(), &error);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        showMessage(true, QStringLiteral("Erro ao exportar"), error);
        return;
    }
    files << base + QStringLiteral(".svg");
    log(QStringLiteral("Imagens exportadas (instantes 0 a %1): %2").arg(sim_.history().back().tick).arg(files.join(QStringLiteral("; "))));
    showMessage(false, QStringLiteral("Imagens exportadas"), files.join(QStringLiteral("\n")));
}

// No fim da simulação, exporta PNG + SVG e mostra a Tela 6 [A2.4]. Cada linha do
// tempo é exportada uma vez, não a cada clique no último instante.
void MainWindow::checkEnd() {
    if (!loaded_ || !sim_.isFinished() || sim_.cursor() + 1 != sim_.history().size()) return;
    if (exportedTimeline_ == timeline_) return;  // esta linha do tempo já foi exportada
    exportedTimeline_ = timeline_;
    stopPlay();

    // Exportação automática da simulação inteira, sem captura de tela [A2.4].
    statusBar()->showMessage(QStringLiteral("Exportando as imagens do gráfico de Gantt…"));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString base = QDir(exportFolder()).filePath(GanttRenderer::defaultBaseName(QFileInfo(configPath_).completeBaseName()));
    QStringList files;
    QString error;
    const bool ok = GanttRenderer::exportPng(base + QStringLiteral(".png"), sim_.history(), gantt_->options(), &error, &files) &&
                    GanttRenderer::exportSvg(base + QStringLiteral(".svg"), sim_.history(), gantt_->options(), &error);
    QApplication::restoreOverrideCursor();
    statusBar()->clearMessage();
    if (ok) files << base + QStringLiteral(".svg");
    log(ok ? QStringLiteral("Imagens exportadas: ") + files.join(QStringLiteral("; "))
           : QStringLiteral("Erro ao exportar as imagens: ") + error);

    // [TELA 6] Resumo do fim da simulação. origem: último snapshot.
    const SystemSnapshot& s = sim_.current();
    QString html = QStringLiteral("<h3>Simulação concluída no instante %1</h3>").arg(s.tick);
    html += QStringLiteral("<p>Algoritmo %1, %2 CPU(s), semente %3.</p>").arg(qs(s.algorithm)).arg(s.cpus.size()).arg(QString::number(s.seed));
    int misses = 0;
    html += QStringLiteral("<table border='1' cellspacing='0' cellpadding='3'><tr><th>Tarefa</th><th>Ocorrências</th>"
                           "<th>Perdas de prazo</th><th>Preempções</th><th>Migrações</th><th>Executou</th><th>Esperou</th></tr>");
    for (const Task& t : s.tasks) {
        if (t.ignored) continue;
        misses += t.deadlineMisses;
        html += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td>%6</td><td>%7</td></tr>")
                    .arg(qs(t.id).toHtmlEscaped()).arg(t.completed).arg(t.deadlineMisses).arg(t.preemptions)
                    .arg(t.migrations).arg(t.runTicks).arg(t.waitTicks);
    }
    html += QStringLiteral("</table><p><b>Total de perdas de prazo: %1</b></p>").arg(misses);
    html += QStringLiteral("<p><b>Tempo das CPUs</b> (A1.2):<br>");
    for (const CPU& c : s.cpus) {
        const double total = std::max<double>(1.0, static_cast<double>(c.ticksBusy + c.ticksOff));
        html += QStringLiteral("CPU%1: ocupada %2 tick(s), desligada %3 tick(s) (%4% do tempo)<br>")
                    .arg(c.id + 1).arg(c.ticksBusy).arg(c.ticksOff).arg(100.0 * c.ticksOff / total, 0, 'f', 1);
    }
    html += QStringLiteral("</p>");
    auto* dialog = new dialogs::EndDialog(html, ok ? files : QStringList(), ok ? QString() : error, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

// -----------------------------------------------------------------------------
// Atualização da tela a partir de history[cursor]
// -----------------------------------------------------------------------------

void MainWindow::refreshAll() {
    if (loaded_) {
        gantt_->setHistory(&sim_.history(), sim_.cursor() + 1, sim_.current().tick);
        clock_->setText(QStringLiteral("Relógio global: instante %1   ").arg(sim_.current().tick));
        goTo_->setValue(static_cast<int>(sim_.current().tick));
        setWindowTitle(QStringLiteral("Simulador de SO — %1").arg(QFileInfo(configPath_).fileName()));
    } else {
        clock_->setText(QStringLiteral("Nenhuma configuração carregada (Arquivo > Abrir configuração)   "));
    }
    refreshState();
    refreshTable();
    refreshDetail();
    refreshActions();
}

// [E1.6] Painel "Estado do sistema" do instante atual: relógio, CPUs e períodos
// desligadas [A1.2], filas e utilização [A1.5.1].
void MainWindow::refreshState() {
    if (!loaded_) {
        state_->setHtml(QStringLiteral("<p>Abra um arquivo de configuração (<b>Arquivo &gt; Abrir configuração</b>).</p>"));
        return;
    }
    const SystemSnapshot& s = sim_.current();
    QString html;
    // [TELA 1 / E1.6a] origem: SystemSnapshot::tick, algorithm, quantum, seed.
    html += QStringLiteral("<p><b>Relógio global:</b> instante %1%2<br><b>Algoritmo:</b> %3 &nbsp; <b>Quantum:</b> %4 "
                           "(não usado por RM/EDF) &nbsp; <b>Semente:</b> %5</p>")
                .arg(s.tick).arg(finished(s) ? QStringLiteral(" (fim)") : QString())
                .arg(qs(s.algorithm)).arg(s.quantum).arg(QString::number(s.seed));

    // [TELA 1 / E1.6b] CPUs: o que executa, tempo ocupada/desligada e os períodos desligada (A1.2).
    // origem: SystemSnapshot::cpus e history[0..cursor] (intervalos com on == false).
    html += QStringLiteral("<p><b>Processadores</b> (%1):<br>").arg(s.cpus.size());
    const auto& h = sim_.history();
    for (int c = 0; c < static_cast<int>(s.cpus.size()); ++c) {
        const CPU& cpu = s.cpus[c];
        QStringList intervals;
        Tick start = -1;
        for (std::size_t k = 0; k <= sim_.cursor(); ++k) {
            const bool off = c < static_cast<int>(h[k].cpus.size()) && !h[k].cpus[c].on;
            if (off && start < 0) start = static_cast<Tick>(k);
            if (!off && start >= 0) {
                intervals << QStringLiteral("[%1, %2)").arg(start).arg(k);
                start = -1;
            }
        }
        if (start >= 0) intervals << QStringLiteral("[%1, …)").arg(start);
        const int shown = 6;
        QString list = intervals.mid(std::max(0, static_cast<int>(intervals.size()) - shown)).join(QStringLiteral(" "));
        if (intervals.size() > shown) list = QStringLiteral("… ") + list;
        const double total = std::max<double>(1.0, static_cast<double>(cpu.ticksBusy + cpu.ticksOff));
        html += QStringLiteral("<b>CPU%1</b>: %2 &nbsp; ocupada %3, desligada %4 tick(s) (%5%)")
                    .arg(c + 1)
                    .arg(cpu.taskIndex >= 0 ? QStringLiteral("executando <b>%1</b>%2").arg(qs(s.tasks[cpu.taskIndex].id).toHtmlEscaped(),
                                                  // aperiódica atendida por servidor (B2, D39)
                                                  s.tasks[cpu.taskIndex].servedBy >= 0
                                                      ? QStringLiteral(" (servidor %1)").arg(qs(s.tasks[s.tasks[cpu.taskIndex].servedBy].id).toHtmlEscaped())
                                                      : QString())
                                            : QStringLiteral("<span style='color:#808080'>desligada</span>"))
                    .arg(cpu.ticksBusy).arg(cpu.ticksOff).arg(100.0 * cpu.ticksOff / total, 0, 'f', 1);
        if (!intervals.isEmpty()) html += QStringLiteral("<br>&nbsp;&nbsp;desligada em: ") + list;
        html += QStringLiteral("<br>");
    }
    html += QStringLiteral("</p>");

    // [TELA 1 / E1.6c] Filas (D1). origem: SystemSnapshot::readyQueue (ordem da fila global) e Task::state.
    std::vector<int> running, dormant, suspended, notArrived, terminated, ignored;
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        const Task& t = s.tasks[i];
        if (t.ignored) { ignored.push_back(i); continue; }
        switch (t.state) {
            case TaskState::Running:    running.push_back(i); break;
            case TaskState::Dormant:    dormant.push_back(i); break;
            case TaskState::Suspended:  suspended.push_back(i); break;
            case TaskState::NotArrived: notArrived.push_back(i); break;
            case TaskState::Terminated: terminated.push_back(i); break;
            default: break;
        }
    }
    auto byId = [&s](std::vector<int>& v) {
        std::sort(v.begin(), v.end(), [&s](int a, int b) { return naturalIdLess(s.tasks[a].id, s.tasks[b].id); });
    };
    for (auto* v : {&running, &dormant, &suspended, &notArrived, &terminated, &ignored}) byId(*v);
    // Aperiódica/esporádica pronta e presa a um servidor que não a executa
    // agora (B2.2, R5): não está em nenhuma fila global, porque só aquele
    // servidor pode atendê-la. A linha diz por que ela espera com CPU livre:
    // o servidor está sem capacidade ou perdeu a CPU para tarefas mais
    // prioritárias (B1.1: aperiódica só executa pelo servidor). origem:
    // Task::state, Task::servedBy e Task::serverBudget do servidor.
    // A linha fica logo abaixo da fila de aperiódicas, de onde essas tarefas saíram.
    QStringList held;
    for (int i = 0; i < static_cast<int>(s.tasks.size()); ++i) {
        const Task& t = s.tasks[i];
        if (t.ignored || t.state != TaskState::Ready || t.servedBy < 0) continue;
        const Task& server = s.tasks[t.servedBy];
        const QString why = usesBudget(server) && server.serverBudget == 0 ? QStringLiteral("sem capacidade")
                                                                           : QStringLiteral("sem CPU");
        held << QStringLiteral("%1 (%2 %3)").arg(qs(t.id).toHtmlEscaped(), qs(server.id).toHtmlEscaped(), why);
    }
    held.sort();
    const QString heldLine = held.empty() ? QString()
        : QStringLiteral("<b>Presas a um servidor, esperando</b> (B2.2): %1<br>").arg(held.join(QStringLiteral(", ")));
    // origem da fila de aperiódicas: SystemSnapshot::aperiodicQueue (B1.1, D34).
    html += QStringLiteral("<p><b>Fila de prontos (global, em ordem):</b> %1<br>"
                           "<b>Fila de aperiódicas/esporádicas (em ordem):</b> %7<br>%8<b>Executando:</b> %2<br>"
                           "<b>Dormentes</b> (esperando a próxima ativação): %3<br><b>Suspensas:</b> %4<br>"
                           "<b>Ainda não chegaram:</b> %5<br><b>Terminadas:</b> %6")
                .arg(idList(s, s.readyQueue), idList(s, running), idList(s, dormant), idList(s, suspended),
                     idList(s, notArrived), idList(s, terminated), idList(s, s.aperiodicQueue), heldLine);
    if (!ignored.empty()) html += QStringLiteral("<br><b>Ignoradas</b> (não simuladas): %1").arg(idList(s, ignored));
    html += QStringLiteral("</p>");

    // [TELA 1 / E1.6d] Utilização. origem: systemUtilization, Utilization::load
    // e Utilization::ceiling (Scheduler.h), as mesmas contas do teste de
    // escalonabilidade [B3] (D50, D53, D68), para o painel nunca discordar do
    // teste que aceita e recusa tarefas.
    const Utilization u = systemUtilization(s.tasks);
    const int cpuCount = static_cast<int>(s.cpus.size());
    const double ceiling = u.ceiling(s.algorithm, cpuCount);
    // No RM com Deferrable Server, o DS vai para o teto (eq. [19] do capítulo).
    const bool dsInCeiling = s.algorithm == "RM" && u.dsCount > 0;
    html += QStringLiteral("<p><b>Utilização</b> U = %1 (%2 tarefa(s) em U; o BS, as aperiódicas e as esporádicas "
                           "atendidas por servidor não entram%6)<br>"
                           "Teto do teste de escalonabilidade (%3, %4 CPU(s)): %5. Na carga e na criação de "
                           "tarefa, a tarefa que levaria U acima do teto é recusada.</p>")
                .arg(u.load(s.algorithm), 0, 'f', 3).arg(u.count()).arg(qs(s.algorithm)).arg(cpuCount).arg(ceiling, 0, 'f', 3)
                .arg(dsInCeiling ? QStringLiteral("; no RM, os Deferrable Servers (U_DS = %1) ficam no teto, "
                                                  "pela eq. [19] do capítulo").arg(u.dsSum, 0, 'f', 3)
                                 : QString());
    state_->setHtml(html);
}

// [E1.7] Tabela de TCBs: uma linha por tarefa, com todos os campos [A1.3], em
// ordem natural de id.
void MainWindow::refreshTable() {
    const int keep = selectedTask();
    // [TELA 1 / E1.7] Uma linha por TCB (A1.3), todas as colunas. origem: SystemSnapshot::tasks de history[cursor].
    static const QStringList headers = {
        QStringLiteral("ID"), QStringLiteral("Estado"), QStringLiteral("CPU"), QStringLiteral("Cor"),
        QStringLiteral("Ingresso"), QStringLiteral("Duração"), QStringLiteral("Período"),
        QStringLiteral("Prazo"), QStringLiteral("Restante"), QStringLiteral("Prazo absoluto"),
        QStringLiteral("Ativações (lib./concl.)"), QStringLiteral("Próx. ativação"),
        QStringLiteral("Perdas de prazo"), QStringLiteral("Preempções"), QStringLiteral("Migrações"),
        QStringLiteral("Executou"), QStringLiteral("Esperou"), QStringLiteral("1º início"),
        QStringLiteral("Término"), QStringLiteral("Eventos"), QStringLiteral("Observação")};
    const QSignalBlocker block(table_);
    if (table_->columnCount() != headers.size()) {
        table_->setColumnCount(headers.size());
        table_->setHorizontalHeaderLabels(headers);
    }
    if (!loaded_) {
        table_->setRowCount(0);
        tableTasks_.clear();
        return;
    }

    const SystemSnapshot& s = sim_.current();
    std::vector<int> order(s.tasks.size());
    for (int i = 0; i < static_cast<int>(order.size()); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&s](int a, int b) { return naturalIdLess(s.tasks[a].id, s.tasks[b].id); });

    // As células são reaproveitadas entre passos e só o texto muda. As colunas
    // só são remedidas quando a lista de tarefas muda ou um texto passa do maior
    // já exibido: recriar e remedir tudo a cada passo custava ~17 ms com 100
    // tarefas.
    const bool rebuild = order != tableTasks_ || table_->rowCount() != static_cast<int>(order.size());
    if (rebuild) {
        table_->setRowCount(0);
        table_->setRowCount(static_cast<int>(order.size()));
        tableTasks_ = order;
        columnChars_.assign(headers.size(), 0);
    }
    bool resize = rebuild;
    for (int r = 0; r < static_cast<int>(tableTasks_.size()); ++r) {
        const Task& t = s.tasks[tableTasks_[r]];
        const Job* job = currentJob(t);
        auto dash = [](Tick v) { return v < 0 ? QStringLiteral("—") : QString::number(v); };
        // Etapa B2 (D39), sem coluna nova: no servidor PS/DS/SS, "Restante" mostra
        // a capacidade restante (serverBudget); na aperiódica presa a um servidor,
        // "Observação" diz qual (B2.2). origem: Task::serverBudget e Task::servedBy.
        QString remaining = job ? QString::number(job->remaining) : QStringLiteral("—");
        if (isServer(t)) {
            remaining = usesBudget(t) ? QStringLiteral("capacidade %1 de %2").arg(t.serverBudget).arg(t.duration)
                                      : QStringLiteral("sem capacidade (BS)");
        }
        QString observation = t.ignored ? qs(t.ignoredReason) : qs(t.blockReason);
        if (t.servedBy >= 0) observation = QStringLiteral("atendida pelo servidor %1").arg(qs(s.tasks[t.servedBy].id));
        const QStringList cells = {
            qs(t.id), t.ignored ? QStringLiteral("Ignorada") : stateName(t.state), t.cpu >= 0 ? QStringLiteral("CPU%1").arg(t.cpu + 1) : QStringLiteral("—"),
            qs(t.color), QString::number(t.arrival), QString::number(t.duration), QString::number(t.period),
            QString::number(t.deadline), remaining,
            job ? deadlineText(*job) + (job->missed ? QStringLiteral(" (perdido)") : QString()) : QStringLiteral("—"),
            QStringLiteral("%1 / %2").arg(t.released).arg(t.completed),
            // O PS/DS/SS ativa além da 10ª enquanto houver aperiódica para ele (D47); o BS não tem ativações.
            (t.released < activationLimit(t) || usesBudget(t)) && t.server != ServerType::BS &&
                    t.state != TaskState::Terminated ? QString::number(t.nextRelease) : QStringLiteral("—"),
            QString::number(t.deadlineMisses), QString::number(t.preemptions), QString::number(t.migrations),
            QString::number(t.runTicks), QString::number(t.waitTicks), dash(t.firstStart), dash(t.finishTime),
            qs(t.rawEvents), observation};
        for (int c = 0; c < cells.size(); ++c) {
            QTableWidgetItem* item = table_->item(r, c);
            if (item == nullptr) {
                item = new QTableWidgetItem;  // a tabela assume a posse do item
                table_->setItem(r, c, item);
            }
            if (item->text() != cells[c]) item->setText(cells[c]);
            if (cells[c].size() > columnChars_[c]) {
                columnChars_[c] = static_cast<int>(cells[c].size());
                resize = true;
            }
            if (t.ignored) item->setForeground(Qt::gray);  // não simulada (D31)
        }
        const QColor color(QStringLiteral("#") + qs(t.color));
        table_->item(r, 3)->setBackground(color);
        table_->item(r, 3)->setForeground(color.lightness() < 128 ? Qt::white : Qt::black);
        if (rebuild && tableTasks_[r] == keep) table_->selectRow(r);
    }
    if (resize) table_->resizeColumnsToContents();
}

// [E1.8] Detalhe da tarefa selecionada: estado, ocorrência atual e avisos.
void MainWindow::refreshDetail() {
    const int index = selectedTask();
    if (!loaded_ || index < 0) {
        detail_->setText(QStringLiteral("Selecione uma tarefa na tabela para ver os detalhes e editar."));
        return;
    }
    // [TELA 1 / E1.8] Detalhe da tarefa selecionada (A1.5.1). origem: TCB em history[cursor].
    const Task& t = sim_.current().tasks[index];
    QString html = QStringLiteral("<b>Tarefa %1</b> — %2").arg(qs(t.id).toHtmlEscaped(), stateName(t.state));
    if (t.state == TaskState::Running) {
        html += t.cpu >= 0 ? QStringLiteral(" na CPU%1").arg(t.cpu + 1) : QStringLiteral(" (servidor executando aperiódicas)");
    }
    // Etapa B2 (D39): capacidade do servidor e servidor da aperiódica [A1.5.1].
    if (usesBudget(t)) html += QStringLiteral("<br>Capacidade restante: %1 de %2").arg(t.serverBudget).arg(t.duration);
    if (t.servedBy >= 0) {
        const Task& server = sim_.current().tasks[t.servedBy];
        html += QStringLiteral("<br>Atendida pelo servidor %1").arg(qs(server.id).toHtmlEscaped());
        // Presa ao servidor e fora da CPU (R5): diz o que ela espera (B2.2).
        if (t.state == TaskState::Ready) {
            html += usesBudget(server) && server.serverBudget == 0
                        ? QStringLiteral(" — esperando a capacidade do servidor voltar")
                        : QStringLiteral(" — esperando o servidor ganhar uma CPU");
        }
    }
    if (const Job* job = currentJob(t); job && !isServer(t)) {
        html += QStringLiteral("<br>Ocorrência atual (nº %1): restam %2 de %3; prazo absoluto %4%5")
                    .arg(t.completed + 1).arg(job->remaining).arg(job->duration).arg(deadlineText(*job))
                    .arg(job->missed ? QStringLiteral(" <span style='color:#c00000'>(perdido)</span>") : QString());
        if (t.jobs.size() > 1) html += QStringLiteral("<br>%1 ocorrência(s) enfileirada(s) depois desta").arg(t.jobs.size() - 1);
    }
    if (t.state == TaskState::Running) {
        html += QStringLiteral("<br><i>\"Executando\" é decidido pelo escalonador: para tirar a tarefa da CPU, use Suspender.</i>");
    }
    // O motivo cita o id, que pode ter '<' ou '&' (D73).
    if (t.ignored) html += QStringLiteral("<br><i>Não simulada: %1</i>").arg(qs(t.ignoredReason).toHtmlEscaped());
    detail_->setText(html);
}

// Habilita só as ações possíveis no estado atual [A5].
void MainWindow::refreshActions() {
    const bool playing = timer_ != nullptr && timer_->isActive();
    const bool atEnd = loaded_ && sim_.cursor() + 1 == sim_.history().size();
    const bool done = loaded_ && sim_.isFinished() && atEnd;
    for (QAction* a : {saveAct_, exportAct_, resetAct_, goAct_, newTaskAct_, systemAct_, zoomInAct_, zoomOutAct_}) {
        if (a) a->setEnabled(loaded_);
    }
    if (backAct_) backAct_->setEnabled(loaded_ && sim_.cursor() > 0);
    if (forwardAct_) forwardAct_->setEnabled(loaded_ && !done);
    if (endAct_) endAct_->setEnabled(loaded_ && !done);
    if (playAct_) playAct_->setEnabled(playing || (loaded_ && !done));
    if (goTo_) goTo_->setEnabled(loaded_);

    // [TELA 1 / E1.9] Ações da tarefa: só as que valem para o estado atual (design.md §9, A5).
    const int index = selectedTask();
    const Task* t = (loaded_ && index >= 0) ? &sim_.current().tasks[index] : nullptr;
    const bool simulated = t != nullptr && !t->ignored;
    const TaskState st = t ? t->state : TaskState::Terminated;
    if (suspendBtn_) {
        suspendBtn_->setEnabled(simulated && (st == TaskState::Ready || st == TaskState::Running || st == TaskState::Dormant));
        resumeBtn_->setEnabled(simulated && st == TaskState::Suspended);
        activateBtn_->setEnabled(simulated && st == TaskState::Dormant && !isAperiodicKind(*t));  // D36
        finishBtn_->setEnabled(simulated && st != TaskState::Terminated);
        removeBtn_->setEnabled(simulated && st != TaskState::Terminated);
        editBtn_->setEnabled(simulated);
    }
}

// -----------------------------------------------------------------------------
// Auxiliares
// -----------------------------------------------------------------------------

int MainWindow::selectedTask() const {
    if (table_ == nullptr) return -1;
    const QList<QTableWidgetItem*> items = table_->selectedItems();
    if (items.isEmpty()) return -1;
    const int row = items.first()->row();
    return row >= 0 && row < static_cast<int>(tableTasks_.size()) ? tableTasks_[row] : -1;
}

// Escreve no registro as ocorrências do instante, exceto os despachos [A2.2].
void MainWindow::logInstant(const SystemSnapshot& s) {
    // [TELA 1 / E1.10] origem: SystemSnapshot::occurrences do instante (A2.2: o que aconteceu em x = tick).
    QStringList parts;
    for (const Occurrence& o : s.occurrences) {
        if (o.type == OccurrenceType::Dispatch) continue;  // o despacho já aparece no Gantt e na tabela
        QString text = GanttRenderer::occurrenceText(o.type);
        if (o.taskIndex >= 0 && o.taskIndex < static_cast<int>(s.tasks.size())) text = qs(s.tasks[o.taskIndex].id) + QStringLiteral(": ") + text;
        else if (o.cpuIndex >= 0) text = QStringLiteral("CPU%1: ").arg(o.cpuIndex + 1) + text;
        if (!o.note.empty()) text += QStringLiteral(" (") + qs(o.note) + QStringLiteral(")");
        parts << text;
    }
    log(QStringLiteral("t=%1  %2").arg(s.tick).arg(parts.isEmpty() ? QStringLiteral("sem eventos") : parts.join(QStringLiteral(" · "))));
}

// Acrescenta uma linha ao registro.
void MainWindow::log(const QString& line) {
    if (log_) log_->appendPlainText(line);
}

// Mostra um erro ou uma informação sem bloquear a janela [A5]. Texto puro: as
// mensagens citam ids, que podem ter '<' ou '&', e o QMessageBox, no modo
// automático, trataria "<b>" como HTML (D73).
void MainWindow::showMessage(bool isError, const QString& title, const QString& text) {
    auto* box = new QMessageBox(isError ? QMessageBox::Warning : QMessageBox::Information, title, text, QMessageBox::Ok, this);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

// Ao fechar a janela, para o play, para o timer não disparar sobre a janela destruída.
void MainWindow::closeEvent(QCloseEvent* event) {
    stopPlay();
    event->accept();
}
