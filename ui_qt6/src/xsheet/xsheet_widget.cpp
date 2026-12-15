/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Pintura da X-Sheet vertical — ver cabeçalho do .h para as regras (§3.4.D). */

#include "xsheet_widget.h"

#include <QContextMenuEvent>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPolygon>
#include <QTimer>
#include <QWheelEvent>

namespace {

/* Paleta do Dark Studio Theme (mesma família do main.cpp). */
constexpr int kBgDark[3] = {30, 30, 32};
constexpr int kHeader[3] = {43, 43, 46};
constexpr int kLine[3] = {60, 60, 64};
constexpr int kText[3] = {220, 220, 224};
constexpr int kTextDim[3] = {140, 140, 146};
constexpr int kAccent[3] = {42, 130, 218};
constexpr int kCellSel[3] = {36, 66, 96};

QColor rgb(const int c[3])
{
    return QColor(c[0], c[1], c[2]);
}

} // namespace

XSheetWidget::XSheetWidget(model::Document* doc, QWidget* parent)
    : QWidget(parent)
    , doc_(doc)
{
    setFocusPolicy(Qt::StrongFocus); /* setas de navegação de frame */
    setMinimumWidth(num_w_ + min_col_w_);

    /* A folha muda sozinha (auto-exposição no fim do traço, novas
     * colunas): assinatura da estrutura → repinta se diferir. */
    auto* timer = new QTimer(this);
    timer->setInterval(250);
    QObject::connect(timer, &QTimer::timeout, this,
                     [this]() { pollStructure(); });
    timer->start();
}

void XSheetWidget::pollStructure()
{
    const int frames = doc_->frameCount();
    const int assets = static_cast<int>(doc_->assetCount());
    const std::size_t tracks = doc_->xsheet().trackCount();
    if (frames != sig_frames_ || assets != sig_assets_ ||
        tracks != sig_tracks_) {
        sig_frames_ = frames;
        sig_assets_ = assets;
        sig_tracks_ = tracks;
        clampScroll();
        update();
    }
}

QSize XSheetWidget::sizeHint() const
{
    return QSize(num_w_ + min_col_w_ * 3, 420);
}

void XSheetWidget::refresh()
{
    clampScroll();
    update();
}

/* ------------------------------------------------------------ Navegação -- */

void XSheetWidget::setFrame(int frame)
{
    if (frame < 0) {
        frame = 0;
    }
    doc_->setFrame(frame);

    /* Mantém a linha do frame atual visível (a folha rola no tempo). */
    const int top = frame * row_h_ - scroll_;
    if (top < 0) {
        scroll_ = frame * row_h_;
    } else if (top > height() - header_h_ - row_h_) {
        scroll_ = frame * row_h_ - (height() - header_h_ - row_h_);
    }
    clampScroll();

    emit frameChanged(frame);
    update();
}

void XSheetWidget::clampScroll()
{
    const int max_scroll =
        doc_->frameCount() * row_h_ - (height() - header_h_);
    if (scroll_ > max_scroll) {
        scroll_ = max_scroll > 0 ? max_scroll : 0;
    }
    if (scroll_ < 0) {
        scroll_ = 0;
    }
}

int XSheetWidget::frameAt(int y) const
{
    const int row = (y - header_h_ + scroll_) / row_h_;
    return row < 0 ? -1 : row;
}

int XSheetWidget::trackX(std::size_t index) const
{
    const int usable = width() - num_w_;
    const std::size_t n = doc_->xsheet().trackCount();
    if (n == 0) {
        return num_w_;
    }
    /* Divisão igual; colunas estreitas são aceitas (sem rolagem horizontal —
     * o tempo é o único eixo rolável, spec §3.4.D). */
    return num_w_ + static_cast<int>((static_cast<std::int64_t>(usable) * index) / n);
}

int XSheetWidget::trackAt(int x) const
{
    const std::size_t n = doc_->xsheet().trackCount();
    if (n == 0 || x < num_w_) {
        return -1;
    }
    const int usable = width() - num_w_;
    std::size_t idx = static_cast<std::size_t>(
        (static_cast<std::int64_t>(x - num_w_) * n) / (usable > 0 ? usable : 1));
    if (idx >= n) {
        idx = n - 1;
    }
    return static_cast<int>(idx);
}

/* -------------------------------------------------------------- Eventos -- */

void XSheetWidget::mousePressEvent(QMouseEvent* ev)
{
    const int frame = frameAt(ev->position().toPoint().y());
    const int track = trackAt(ev->position().toPoint().x());
    if (frame >= 0) {
        setFrame(frame);
    }
    if (track >= 0) {
        const model::XSheetTrack* t =
            doc_->xsheet().trackAt(static_cast<std::size_t>(track));
        if (t) {
            doc_->setActiveTrack(t->track_id);
            update();
        }
    }
    /* Seleção da célula (alvo dos atalhos e do menu de contexto). */
    sel_frame_ = frame;
    sel_track_ = (track >= 0)
                     ? (doc_->xsheet().trackAt(static_cast<std::size_t>(track))
                            ->track_id)
                     : 0;
    update();
}

void XSheetWidget::wheelEvent(QWheelEvent* ev)
{
    scroll_ -= ev->angleDelta().y(); /* rolagem = tempo */
    clampScroll();
    update();
    ev->accept();
}

void XSheetWidget::keyPressEvent(QKeyEvent* ev)
{
    const int cur = doc_->frame();
    switch (ev->key()) {
    case Qt::Key_Down:      /* tempo desce: próximo frame está abaixo */
    case Qt::Key_PageDown:
        setFrame(cur + (ev->key() == Qt::Key_PageDown ? 10 : 1));
        return;
    case Qt::Key_Up:        /* frame anterior está acima */
    case Qt::Key_PageUp:
        setFrame(cur - (ev->key() == Qt::Key_PageUp ? 10 : 1));
        return;
    case Qt::Key_Home:
        setFrame(0);
        return;
    case Qt::Key_End:
        setFrame(doc_->frameCount() > 0 ? doc_->frameCount() - 1 : 0);
        return;
    /* Edição da célula SELECIONADA (Fase 3 — tudo com undo). */
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        doClear();
        return;
    case Qt::Key_K: /* ● Genga */
        doMark(model::CellMark::Keyframe);
        return;
    case Qt::Key_I: /* ○ Douga (in-between) */
        doMark(model::CellMark::InBetween);
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(ev);
}

/* --------------------------------------------------- Edição da folha ------ */

void XSheetWidget::doExpose(std::uint64_t asset_id)
{
    if (sel_track_ == 0 || sel_frame_ < 0) {
        return;
    }
    const bool changed = doc_->exposeU(sel_track_, sel_frame_, asset_id);
    emit sheetEdited(changed);
    update();
}

void XSheetWidget::doMark(model::CellMark mark)
{
    if (sel_track_ == 0 || sel_frame_ < 0) {
        return;
    }
    const bool changed = doc_->setMarkU(sel_track_, sel_frame_, mark);
    emit sheetEdited(changed);
    update();
}

void XSheetWidget::doClear()
{
    if (sel_track_ == 0 || sel_frame_ < 0) {
        return;
    }
    const bool changed = doc_->clearCellU(sel_track_, sel_frame_);
    emit sheetEdited(changed);
    update();
}

void XSheetWidget::doRename()
{
    if (sel_track_ == 0 || sel_frame_ < 0) {
        return;
    }
    const std::uint64_t id = doc_->assetAt(sel_track_, sel_frame_);
    const model::DrawingAsset* asset = doc_->findAsset(id);
    if (!asset) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("Renomear desenho"),
        QStringLiteral("Rótulo exibido na folha:"), QLineEdit::Normal,
        QString::fromStdString(asset->label), &ok);
    if (!ok) {
        return;
    }
    const bool changed = doc_->renameAsset(id, name.toStdString());
    emit sheetEdited(changed);
    update();
}

void XSheetWidget::doNewDrawing()
{
    if (sel_track_ == 0 || sel_frame_ < 0) {
        return;
    }
    const std::uint64_t id = doc_->newDrawingAt(sel_track_, sel_frame_);
    emit sheetEdited(id != 0);
    update();
}

void XSheetWidget::contextMenuEvent(QContextMenuEvent* ev)
{
    const int frame = frameAt(ev->pos().y());
    const int track = trackAt(ev->pos().x());
    const model::XSheetTrack* t =
        track >= 0 ? doc_->xsheet().trackAt(static_cast<std::size_t>(track))
                   : nullptr;
    if (frame < 0 || !t) {
        QWidget::contextMenuEvent(ev);
        return;
    }

    /* Célula-alvo = onde o botão direito foi pressionado. */
    sel_track_ = t->track_id;
    sel_frame_ = frame;
    setFrame(frame);
    doc_->setActiveTrack(t->track_id);
    update();

    const std::uint64_t cur = doc_->assetAt(sel_track_, sel_frame_);
    QMenu menu(this);

    /* Expor desenho existente (Cel Bank — Desenho ≠ Exposição, pilar 4). */
    QMenu* exposeMenu = menu.addMenu(QStringLiteral("Expor desenho"));
    const std::vector<std::uint64_t> ids = doc_->assetIds();
    if (ids.empty()) {
        exposeMenu->addAction(QStringLiteral("(sem desenhos no banco)"))
            ->setEnabled(false);
    }
    for (const std::uint64_t id : ids) {
        const model::DrawingAsset* a = doc_->findAsset(id);
        if (!a) {
            continue;
        }
        QAction* act = exposeMenu->addAction(
            QStringLiteral("%1  (id %2)")
                .arg(QString::fromStdString(a->label))
                .arg(id));
        act->setCheckable(true);
        act->setChecked(id == cur);
        QObject::connect(act, &QAction::triggered, this,
                         [this, id]() { doExpose(id); });
    }
    menu.addAction(QStringLiteral("Novo desenho aqui"), this,
                   [this]() { doNewDrawing(); });
    menu.addSeparator();

    QAction* key = menu.addAction(QStringLiteral("Marcar ● Genga  (K)"), this,
                                  [this]() { doMark(model::CellMark::Keyframe); });
    QAction* inb = menu.addAction(QStringLiteral("Marcar ○ Douga  (I)"), this,
                                  [this]() { doMark(model::CellMark::InBetween); });
    QAction* none = menu.addAction(QStringLiteral("Marcar — (nenhuma)"), this,
                                   [this]() { doMark(model::CellMark::None); });
    const bool has_cell = cur != 0;
    key->setEnabled(has_cell);
    inb->setEnabled(has_cell);
    none->setEnabled(has_cell);
    menu.addSeparator();

    menu.addAction(QStringLiteral("Renomear desenho…"), this,
                   [this]() { doRename(); });
    QAction* clr = menu.addAction(QStringLiteral("Limpar célula  (Delete)"),
                                  this, [this]() { doClear(); });
    clr->setEnabled(has_cell);

    menu.exec(ev->globalPos());
}

/* -------------------------------------------------------------- Pintura -- */

void XSheetWidget::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), rgb(kBgDark));
    p.setRenderHint(QPainter::TextAntialiasing);

    const model::XSheet& sheet = doc_->xsheet();
    const std::size_t n_tracks = sheet.trackCount();
    const int cur_frame = doc_->frame();

    /* Quantas linhas cabem (para o laço de desenho). */
    const int visible_rows = (height() - header_h_) / row_h_ + 2;
    const int first_frame = scroll_ / row_h_;
    const int last_frame = first_frame + visible_rows;

    /* ---- Células (antes do cabeçalho para a grade não cobrir os rótulos) -- */
    for (int f = first_frame; f <= last_frame && f < doc_->frameCount(); f++) {
        const int y = header_h_ + f * row_h_ - scroll_;

        /* Linha do tempo atual (cursor de reprodução). */
        if (f == cur_frame) {
            p.fillRect(0, y, width(), row_h_, QColor(kAccent[0], kAccent[1],
                                                     kAccent[2], 70));
        }

        /* Grade horizontal. */
        p.setPen(rgb(kLine));
        p.drawLine(0, y, width(), y);

        for (std::size_t c = 0; c < n_tracks; c++) {
            const model::XSheetTrack* track = sheet.trackAt(c);
            if (!track) {
                continue;
            }
            const int x0 = trackX(c);
            const int x1 = trackX(c + 1);
            const bool selected =
                f == sel_frame_ && track->track_id == sel_track_;
            const model::ExposureCell* cell =
                sheet.cellAt(track->track_id, f);
            if (!cell || cell->drawing_asset_id == 0) {
                if (selected) {
                    p.setPen(QColor(240, 240, 244));
                    p.drawRect(x0, y, x1 - x0, row_h_);
                }
                continue;
            }

            /* Célula preenchida: rótulo do desenho + marca ●/○. */
            p.fillRect(x0 + 1, y + 1, x1 - x0 - 2, row_h_ - 2,
                       rgb(kCellSel));
            const model::DrawingAsset* asset =
                doc_->findAsset(cell->drawing_asset_id);
            p.setPen(rgb(kText));
            p.drawText(x0 + 6, y, x1 - x0 - 20, row_h_,
                       Qt::AlignVCenter | Qt::AlignLeft,
                       asset ? QString::fromStdString(asset->label)
                             : QStringLiteral("?"));

            if (cell->mark == model::CellMark::Keyframe) {
                p.setPen(rgb(kText));
                p.drawText(x1 - 16, y, 12, row_h_,
                           Qt::AlignVCenter | Qt::AlignRight,
                           QStringLiteral("●"));
            } else if (cell->mark == model::CellMark::InBetween) {
                p.setPen(rgb(kTextDim));
                p.drawText(x1 - 16, y, 12, row_h_,
                           Qt::AlignVCenter | Qt::AlignRight,
                           QStringLiteral("○"));
            }

            /* Linha de continuidade (hold): liga esta célula à de cima —
             * a exposição contínua é comprimento vertical. */
            const model::ExposureCell* above =
                f > 0 ? sheet.cellAt(track->track_id, f - 1) : nullptr;
            if (above && above->drawing_asset_id == cell->drawing_asset_id) {
                p.setPen(QPen(rgb(kText), 2));
                p.drawLine((x0 + x1) / 2, y - row_h_, (x0 + x1) / 2, y);
            }

            if (selected) { /* moldura da célula selecionada */
                p.setPen(QColor(240, 240, 244));
                p.drawRect(x0, y, x1 - x0, row_h_);
            }
        }
    }

    /* Grade vertical das colunas. */
    p.setPen(rgb(kLine));
    for (std::size_t c = 0; c <= n_tracks; c++) {
        const int x = trackX(c);
        p.drawLine(x, 0, x, height());
    }
    p.drawLine(num_w_, 0, num_w_, height());

    /* ---- Coluna de números de frame (fixa à esquerda) -------------------- */
    p.fillRect(0, 0, num_w_, height(), rgb(kHeader));
    p.setPen(rgb(kLine));
    p.drawLine(num_w_, 0, num_w_, height());
    p.setFont(QFont(p.font().family(), 8));
    for (int f = first_frame; f <= last_frame; f++) {
        const int y = header_h_ + f * row_h_ - scroll_;
        p.setPen(f == cur_frame ? rgb(kText) : rgb(kTextDim));
        p.drawText(0, y, num_w_ - 8, row_h_,
                   Qt::AlignVCenter | Qt::AlignRight,
                   QString::number(f + 1)); /* folha tradicional: 1-based */
    }

    /* Cursor de reprodução: triângulo apontando para a linha atual. */
    const int cy = header_h_ + cur_frame * row_h_ - scroll_;
    p.setPen(Qt::NoPen);
    p.setBrush(rgb(kAccent));
    QPolygon tri;
    tri << QPoint(num_w_ - 9, cy + row_h_ / 2 - 5)
        << QPoint(num_w_ - 1, cy + row_h_ / 2)
        << QPoint(num_w_ - 9, cy + row_h_ / 2 + 5);
    p.drawPolygon(tri);

    /* ---- Cabeçalho de colunas (fixo no topo) ---------------------------- */
    p.fillRect(0, 0, width(), header_h_, rgb(kHeader));
    p.setPen(rgb(kLine));
    p.drawLine(0, header_h_, width(), header_h_);
    p.drawLine(0, 0, width(), 0);

    p.setPen(rgb(kTextDim));
    p.drawText(0, 0, num_w_ - 8, header_h_,
               Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("FRAME"));

    for (std::size_t c = 0; c < n_tracks; c++) {
        const model::XSheetTrack* track = sheet.trackAt(c);
        if (!track) {
            continue;
        }
        const int x0 = trackX(c);
        const int x1 = trackX(c + 1);
        const bool sel = track->track_id == doc_->activeTrack();
        if (sel) {
            p.fillRect(x0 + 1, 0, x1 - x0 - 1, header_h_,
                       QColor(kAccent[0], kAccent[1], kAccent[2], 60));
        }
        p.setPen(sel ? rgb(kText) : rgb(kTextDim));
        p.drawText(x0 + 4, 0, x1 - x0 - 8, header_h_,
                   Qt::AlignVCenter | Qt::AlignLeft,
                   QString::fromStdString(track->name));
    }
}
