/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* X-Sheet VERTICAL na UI (spec §3.4.D — decisão v1.2):
 *  - cabeçalho de colunas (camadas) FIXO no topo;
 *  - coluna de números de frame FIXA à esquerda;
 *  - rolagem EXCLUSIVAMENTE vertical = tempo (o tempo desce);
 *  - cursor de reprodução = linha destacada que desce com o frame;
 *  - setas ↑/↓ = frame anterior/próximo (a seta anda com o tempo).
 * Edição da folha (Fase 3): menu de contexto por célula (expor/renomear/
 * marcar ●/○/limpar) + atalhos — tudo via Document::*U (com undo). */

#pragma once

#include "model/document.hpp"

#include <QWidget>

class XSheetWidget : public QWidget {
    Q_OBJECT

public:
    explicit XSheetWidget(model::Document* doc, QWidget* parent = nullptr);

    QSize sizeHint() const override;

public slots:
    /* Redesenha após undo/redo/novo desenho (a UI não é QObject). */
    void refresh();

signals:
    void frameChanged(int frame);
    /* Estrutura da folha mudou (expor/limpar/marcar…) — a UI redesenha. */
    void sheetEdited(bool changed);

protected:
    void paintEvent(QPaintEvent* ev) override;
    void mousePressEvent(QMouseEvent* ev) override;
    void wheelEvent(QWheelEvent* ev) override;
    void keyPressEvent(QKeyEvent* ev) override;
    void contextMenuEvent(QContextMenuEvent* ev) override;

private:
    void setFrame(int frame);
    void clampScroll();
    void pollStructure();          /* repinta quando a folha muda sozinha   */
    int frameAt(int y) const;       /* linha (frame) na posição y da tela  */
    int trackAt(int x) const;       /* coluna na posição x da tela         */
    int trackX(std::size_t index) const;
    /* Edições da folha (emitem sheetEdited com o resultado). */
    void doExpose(std::uint64_t asset_id);
    void doMark(model::CellMark mark);
    void doClear();
    void doRename();
    void doNewDrawing();

    model::Document* doc_;
    int scroll_ = 0;        /* pixels rolados no eixo do tempo             */
    int row_h_ = 22;        /* altura de um frame (linha)                  */
    int header_h_ = 26;     /* altura do cabeçalho de colunas              */
    int num_w_ = 52;        /* largura da coluna de números de frame       */
    int min_col_w_ = 72;    /* largura mínima de uma coluna                */

    /* Célula selecionada (alvo dos atalhos e do menu de contexto). */
    std::uint64_t sel_track_ = 0;
    int sel_frame_ = -1;

    /* Assinatura da estrutura da folha (detecção de auto-exposição etc.). */
    int sig_frames_ = -1;
    int sig_assets_ = -1;
    std::size_t sig_tracks_ = 0;
};
