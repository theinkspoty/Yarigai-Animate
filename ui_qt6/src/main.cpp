/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Executável Yarigai — janela principal com identidade obrigatória do
 * estúdio (spec §1.2: título, Sobre e rodapé creditando o Inkspoty). */

#include "model/document.hpp"
#include "viewport/canvas_widget.h"
#include "xsheet/xsheet_widget.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDockWidget>
#include <QKeySequence>
#include <QLoggingCategory>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPalette>
#include <QStatusBar>

#include <cstdio>
#include <cstdlib>

#ifndef YARIGAI_VERSION
#define YARIGAI_VERSION "0.0.0"
#endif

namespace {

/* Qt 6.12: o handler padrão só escreve no console quando stderr é um TTY —
 * redirecionar para arquivo (`> log 2>&1`) engole qInfo/qWarning. Este
 * handler grava direto, com flush, para o log do estúdio sempre funcionar. */
void studioMessageHandler(QtMsgType type, const QMessageLogContext& context,
                          const QString& message)
{
    const char* tag = "INFO";
    switch (type) {
    case QtDebugMsg: tag = "DEBUG"; break;
    case QtInfoMsg: tag = "INFO"; break;
    case QtWarningMsg: tag = "WARN"; break;
    case QtCriticalMsg: tag = "CRIT"; break;
    case QtFatalMsg: tag = "FATAL"; break;
    }
    const QByteArray msg = message.toLocal8Bit();
    if (context.category && qstrcmp(context.category, "default") != 0) {
        std::fprintf(stderr, "[%s] %s: %s\n", context.category, tag,
                     msg.constData());
    } else {
        std::fprintf(stderr, "%s: %s\n", tag, msg.constData());
    }
    std::fflush(stderr);
    if (type == QtFatalMsg) {
        std::abort();
    }
}

} // namespace

int main(int argc, char* argv[])
{
    qInstallMessageHandler(studioMessageHandler);
    QApplication app(argc, argv);
    /* Entrada sem compressão (anexo melhorias §2.1): no Wayland o default é
     * comprimir mouse-moves — desligar para todos os pacotes chegarem à UI. */
    app.setAttribute(Qt::AA_CompressHighFrequencyEvents, false);
    QApplication::setApplicationName(QStringLiteral("Yarigai"));
    QApplication::setOrganizationName(QStringLiteral("Inkspoty"));
    QApplication::setApplicationVersion(QStringLiteral(YARIGAI_VERSION));
    app.setStyle(QStringLiteral("Fusion"));

    /* Dark Studio Theme mínimo (spec §3.4 — themes/dark.qss na Fase 2b). */
    QPalette dark;
    dark.setColor(QPalette::Window, QColor(43, 43, 46));
    dark.setColor(QPalette::WindowText, Qt::white);
    dark.setColor(QPalette::Base, QColor(30, 30, 32));
    dark.setColor(QPalette::AlternateBase, QColor(53, 53, 55));
    dark.setColor(QPalette::Text, Qt::white);
    dark.setColor(QPalette::Button, QColor(53, 53, 55));
    dark.setColor(QPalette::ButtonText, Qt::white);
    dark.setColor(QPalette::Highlight, QColor(42, 130, 218));
    dark.setColor(QPalette::HighlightedText, Qt::black);
    app.setPalette(dark);

    model::Document document(1600, 900);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("Yarigai — Estúdio Inkspoty"));

    auto* canvas = new CanvasWidget(&document, &window);
    window.setCentralWidget(canvas);

    /* X-Sheet vertical à direita (spec §3.4.D — único eixo temporal). */
    auto* xsheet = new XSheetWidget(&document, &window);
    auto* dock = new QDockWidget(QStringLiteral("X-Sheet"), &window);
    dock->setObjectName(QStringLiteral("xsheetDock"));
    dock->setWidget(xsheet);
    dock->setFeatures(QDockWidget::DockWidgetMovable |
                      QDockWidget::DockWidgetFloatable);
    window.addDockWidget(Qt::RightDockWidgetArea, dock);
    QObject::connect(xsheet, &XSheetWidget::frameChanged, canvas,
                     [canvas](int) { canvas->update(); });
    /* Edição estrutural da folha (expor/limpar/marcar/renomear). */
    QObject::connect(xsheet, &XSheetWidget::sheetEdited, &window,
                     [&](bool changed) {
                         canvas->update();
                         window.statusBar()->showMessage(
                             changed ? QStringLiteral(
                                 "Folha atualizada — Ctrl+Z desfaz")
                                     : QStringLiteral("Nada a alterar"),
                             2500);
                     });

    QMenu* edit = window.menuBar()->addMenu(QStringLiteral("&Editar"));
    QAction* undoAction = edit->addAction(QStringLiteral("&Desfazer"));
    undoAction->setShortcut(QKeySequence::Undo); /* Ctrl+Z */
    QAction* redoAction = edit->addAction(QStringLiteral("&Refazer"));
    redoAction->setShortcut(QKeySequence::Redo); /* Ctrl+Shift+Z / Ctrl+Y */
    edit->addSeparator();
    QAction* clearAction = edit->addAction(QStringLiteral("Limpar &Histórico"));

    /* Light Table / Onion Skin (spec §3.3.B). */
    QMenu* view = window.menuBar()->addMenu(QStringLiteral("&Exibir"));
    QAction* onionAction = view->addAction(QStringLiteral("&Light Table (Onion Skin)"));
    onionAction->setCheckable(true);
    onionAction->setShortcut(Qt::Key_F7);
    QMenu* onionMode = view->addMenu(QStringLiteral("Modo da &Light Table"));
    QAction* relAction =
        onionMode->addAction(QStringLiteral("&Relativo ao cel (padrão japonês)"));
    QAction* absAction =
        onionMode->addAction(QStringLiteral("&Absoluto por frame"));
    relAction->setCheckable(true);
    absAction->setCheckable(true);
    relAction->setChecked(true);
    auto* modeGroup = new QActionGroup(view);
    modeGroup->addAction(relAction);
    modeGroup->addAction(absAction);
    modeGroup->setExclusive(true);

    /* Ferramentas: pincel (B) × balde de tinta (G) — spec §3.3.E. */
    QMenu* tools = window.menuBar()->addMenu(QStringLiteral("&Ferramentas"));
    QAction* brushAction = tools->addAction(QStringLiteral("&Pincel"));
    brushAction->setCheckable(true);
    brushAction->setChecked(true);
    brushAction->setShortcut(QKeySequence(Qt::Key_B));
    QAction* fillAction = tools->addAction(QStringLiteral("&Balde de Tinta"));
    fillAction->setCheckable(true);
    fillAction->setShortcut(QKeySequence(Qt::Key_G));
    auto* toolGroup = new QActionGroup(tools);
    toolGroup->addAction(brushAction);
    toolGroup->addAction(fillAction);
    toolGroup->setExclusive(true);

    QMenu* help = window.menuBar()->addMenu(QStringLiteral("&Ajuda"));
    QAction* about = help->addAction(QStringLiteral("&Sobre o Yarigai"));
    QObject::connect(about, &QAction::triggered, &window, [&window]() {
        QMessageBox::about(
            &window, QStringLiteral("Sobre o Yarigai"),
            QStringLiteral(
                "<b>Yarigai</b> — software de ilustração e animação 2D<br>"
                "Desenvolvido pelo <b>Estúdio Inkspoty</b><br><br>"
                "Versão %1<br>"
                "© Inkspoty. Todos os direitos reservados.")
                .arg(QApplication::applicationVersion()));
    });

    window.statusBar()->showMessage(
        QStringLiteral("Yarigai — Desenvolvido pelo Estúdio Inkspoty"));

    /* Histórico CoW (spec §3.4): o documento troca de grade em O(1). */
    QObject::connect(undoAction, &QAction::triggered, &window, [&]() {
        if (document.undo()) {
            canvas->update();
            xsheet->refresh();
            window.statusBar()->showMessage(QStringLiteral("Desfeito"), 2000);
        } else {
            window.statusBar()->showMessage(QStringLiteral("Nada a desfazer"), 2000);
        }
    });
    QObject::connect(redoAction, &QAction::triggered, &window, [&]() {
        if (document.redo()) {
            canvas->update();
            xsheet->refresh();
            window.statusBar()->showMessage(QStringLiteral("Refeito"), 2000);
        } else {
            window.statusBar()->showMessage(QStringLiteral("Nada a refazer"), 2000);
        }
    });
    QObject::connect(clearAction, &QAction::triggered, &window, [&]() {
        document.clearHistory();
        xsheet->refresh();
        window.statusBar()->showMessage(QStringLiteral("Histórico limpo"), 2000);
    });

    /* Light Table: liga/desliga e escolhe o modo de resolução. */
    QObject::connect(onionAction, &QAction::toggled, &window,
                     [&](bool on) {
                         document.lightTable().settings.enabled = on;
                         canvas->update();
                         window.statusBar()->showMessage(
                             on ? QStringLiteral("Light Table ligada (F7)")
                                : QStringLiteral("Light Table desligada"),
                             2000);
                     });
    QObject::connect(relAction, &QAction::triggered, &window, [&]() {
        document.lightTable().settings.relative_to_cel = true;
        canvas->update();
    });
    QObject::connect(absAction, &QAction::triggered, &window, [&]() {
        document.lightTable().settings.relative_to_cel = false;
        canvas->update();
    });

    /* Balde de tinta: troca a ferramenta e reporta o preenchimento. */
    QObject::connect(brushAction, &QAction::triggered, &window, [&]() {
        canvas->setTool(CanvasWidget::Tool::Brush);
        window.statusBar()->showMessage(QStringLiteral("Pincel (B)"), 2000);
    });
    QObject::connect(fillAction, &QAction::triggered, &window, [&]() {
        canvas->setTool(CanvasWidget::Tool::Fill);
        window.statusBar()->showMessage(
            QStringLiteral("Balde de Tinta (G) — clique na área"), 3000);
    });
    QObject::connect(canvas, &CanvasWidget::fillApplied, &window,
                     [&](int pixels) {
                         xsheet->refresh(); /* pode ter auto-exposto */
                         if (pixels > 0) {
                             window.statusBar()->showMessage(
                                 QStringLiteral("Preenchidos: %1 px")
                                     .arg(pixels),
                                 3000);
                         } else {
                             window.statusBar()->showMessage(
                                 QStringLiteral(
                                     "Nada a pintar (clique na linha ou fora)"),
                                 3000);
                         }
                     });

    window.adjustSize();
    window.show();

    return app.exec();
}
