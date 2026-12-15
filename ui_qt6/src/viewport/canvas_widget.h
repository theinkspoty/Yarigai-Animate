/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Viewport 2a: canvas QWidget + QImage (composição por software).
 * Fronteira isolada em Document::compositeToRgba8() — o QRhiWidget da
 * Fase 2b substitui esta classe sem tocar no app_model. */

#pragma once

#include "input/spsc_ring_buffer.hpp"
#include "model/document.hpp"

#include <QImage>
#include <QPointF>
#include <QWidget>

class CanvasWidget : public QWidget {
    Q_OBJECT

public:
    enum class Tool { Brush, Fill };

    explicit CanvasWidget(model::Document* doc, QWidget* parent = nullptr);

    void setTool(Tool t) { tool_ = t; }
    Tool tool() const { return tool_; }

signals:
    /* Pixels preenchidos pelo balde (0 = clique na linha/fora). */
    void fillApplied(int pixels);

protected:
    void paintEvent(QPaintEvent* ev) override;
    void mousePressEvent(QMouseEvent* ev) override;
    void mouseMoveEvent(QMouseEvent* ev) override;
    void mouseReleaseEvent(QMouseEvent* ev) override;
    void tabletEvent(QTabletEvent* ev) override;

private:
    struct InputEvent {
        StrokePoint point;
        std::uint8_t kind; /* 0 = begin, 1 = update, 2 = end */
    };

    void pushEvent(std::uint8_t kind, const QPointF& pos, qreal pressure,
                   quint64 timestamp_ms);
    void drainEvents();

    model::Document* doc_;
    yarigai::SpscRing<InputEvent, 4096> ring_;
    QImage image_;
    bool pen_down_ = false;
    Tool tool_ = Tool::Brush;
};
