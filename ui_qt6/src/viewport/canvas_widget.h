/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Viewport 2b (incremento 2b-1): QRhiWidget + Vulkan.
 * - Composição CPU (Document::compositeToRgba8) → textura RGBA8 → quad
 *   full-screen; upload só quando o frame está sujo.
 * - Pan/zoom futuro = atualização do uniform de 48 B (escala/deslocamento),
 *   sem recriar pipeline nem re-upload de textura.
 * - Fallback por software: se o device QRhi não nascer ou os recursos
 *   falharem, volta ao QPainter com o mesmo resultado visual.
 * Fronteira isolada em Document::compositeToRgba8() — o app_model não muda. */

#pragma once

#include "input/spsc_ring_buffer.hpp"
#include "model/document.hpp"

#include <QImage>
#include <QPointF>
#include <QtWidgets/qrhiwidget.h>

class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiGraphicsPipeline;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;

class CanvasWidget : public QRhiWidget {
    Q_OBJECT

public:
    enum class Tool { Brush, Fill };

    explicit CanvasWidget(model::Document* doc, QWidget* parent = nullptr);
    ~CanvasWidget() override;

    void setTool(Tool t) { tool_ = t; }
    Tool tool() const { return tool_; }

signals:
    /* Pixels preenchidos pelo balde (0 = clique na linha/fora). */
    void fillApplied(int pixels);

protected:
    /* QRhiWidget: criação/render/liberação dos recursos gráficos. */
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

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

    enum class GpuState { NotTried, Ok, Failed };

    void pushEvent(std::uint8_t kind, const QPointF& pos, qreal pressure,
                   quint64 timestamp_ms);
    void drainEvents();
    void softwarePaint();
    bool createPipeline();
    void destroyGpu();

    model::Document* doc_;
    yarigai::SpscRing<InputEvent, 4096> ring_;
    QImage image_;
    bool pen_down_ = false;
    Tool tool_ = Tool::Brush;

    /* Estado gráfico (2b-1). */
    GpuState gpu_state_ = GpuState::NotTried;
    QRhiTexture* tex_ = nullptr;
    QRhiSampler* sampler_ = nullptr;
    QRhiBuffer* ubo_buf_ = nullptr;
    QRhiShaderResourceBindings* srb_ = nullptr;
    QRhiGraphicsPipeline* ps_ = nullptr;
    bool tex_dirty_ = false;
    /* 48 B: escala.xy, offset.xy, folga — ver shaders/quad.vert. */
    float ubo_data_[12] = {1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                           0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
};
