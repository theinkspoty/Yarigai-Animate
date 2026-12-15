/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Viewport por software: eventos → SPSC Ring → Documento → composição. */

#include "canvas_widget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTabletEvent>

CanvasWidget::CanvasWidget(model::Document* doc, QWidget* parent)
    : QWidget(parent)
    , doc_(doc)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);

    image_ = QImage(doc_->width(), doc_->height(), QImage::Format_RGBA8888);
    image_.fill(Qt::white);
    setFixedSize(doc_->width(), doc_->height());
}

void CanvasWidget::pushEvent(std::uint8_t kind, const QPointF& pos,
                             qreal pressure, quint64 timestamp_ms)
{
    InputEvent ev;
    ev.kind = kind;
    ev.point.x = static_cast<float>(pos.x());
    ev.point.y = static_cast<float>(pos.y());
    ev.point.pressure = static_cast<float>(pressure < 0.0 ? 0.0
                                            : (pressure > 1.0 ? 1.0 : pressure));
    ev.point.tilt_x = 0.0f;
    ev.point.tilt_y = 0.0f;
    ev.point.rotation = 0.0f;
    ev.point.timestamp = static_cast<double>(timestamp_ms) / 1000.0;

    if (!ring_.push(ev)) {
        /* Fila cheia (rajada extrema): drena imediatamente e tenta de novo. */
        drainEvents();
        (void)ring_.push(ev);
    }
    update(); /* repaint coalescido pelo Qt — o paintEvent drena a fila */
}

void CanvasWidget::drainEvents()
{
    InputEvent ev;
    while (ring_.pop(ev)) {
        switch (ev.kind) {
        case 0:
            doc_->beginStroke(ev.point.x, ev.point.y, ev.point.pressure,
                              ev.point.timestamp);
            break;
        case 1:
            doc_->strokeTo(ev.point.x, ev.point.y, ev.point.pressure,
                           ev.point.timestamp);
            break;
        case 2:
            doc_->endStroke();
            break;
        default:
            break;
        }
    }
}

void CanvasWidget::paintEvent(QPaintEvent*)
{
    drainEvents();
    doc_->compositeToRgba8(image_.bits(), image_.width(), image_.height());

    QPainter painter(this);
    painter.drawImage(0, 0, image_);
}

void CanvasWidget::mousePressEvent(QMouseEvent* ev)
{
    if (ev->button() != Qt::LeftButton) {
        return;
    }
    if (tool_ == Tool::Fill) {
        /* Balde: clique único (não entra no ring de traço). */
        const QPoint p = ev->position().toPoint();
        const std::size_t n = doc_->fillAt(p.x(), p.y(), model::FillOptions{});
        emit fillApplied(static_cast<int>(n));
        update();
        return;
    }
    pen_down_ = true;
    pushEvent(0, ev->position(), 1.0, ev->timestamp());
}

void CanvasWidget::mouseMoveEvent(QMouseEvent* ev)
{
    if (!pen_down_) {
        return;
    }
    pushEvent(1, ev->position(), 1.0, ev->timestamp());
}

void CanvasWidget::mouseReleaseEvent(QMouseEvent* ev)
{
    if (ev->button() != Qt::LeftButton || !pen_down_) {
        return;
    }
    pen_down_ = false;
    pushEvent(2, ev->position(), 1.0, ev->timestamp());
}

void CanvasWidget::tabletEvent(QTabletEvent* ev)
{
    switch (ev->type()) {
    case QEvent::TabletPress:
        if (tool_ == Tool::Fill) {
            const QPoint p = ev->position().toPoint();
            const std::size_t n =
                doc_->fillAt(p.x(), p.y(), model::FillOptions{});
            emit fillApplied(static_cast<int>(n));
            update();
            break;
        }
        pen_down_ = true;
        pushEvent(0, ev->position(), ev->pressure(), ev->timestamp());
        break;
    case QEvent::TabletMove:
        if (pen_down_) {
            pushEvent(1, ev->position(), ev->pressure(), ev->timestamp());
        }
        break;
    case QEvent::TabletRelease:
        pen_down_ = false;
        pushEvent(2, ev->position(), ev->pressure(), ev->timestamp());
        break;
    default:
        break;
    }
}
