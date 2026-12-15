/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Viewport 2b-1: eventos → SPSC Ring → Documento → composição CPU →
 * textura QRhi (Vulkan) → quad full-screen. Fallback software por QPainter. */

#include "canvas_widget.h"

#include <QDebug>
#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTabletEvent>

#include <rhi/qrhi.h>
#include <rhi/qshader.h>

namespace {

/* Os .qsb são embutidos por qt6_add_shaders (PREFIX "/"). Tenta também o
 * caminho sem subdiretório para tolerar variação de alias do recurso. */
QShader loadShader(const char* name)
{
    const QStringList candidates = {
        QStringLiteral(":/shaders/%1").arg(QLatin1String(name)),
        QStringLiteral(":/%1").arg(QLatin1String(name)),
    };
    for (const QString& path : candidates) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            QShader s = QShader::fromSerialized(f.readAll());
            if (s.isValid()) {
                return s;
            }
        }
    }
    qWarning("Yarigai: shader .qsb nao encontrado/invalido: %s", name);
    return QShader();
}

} // namespace

CanvasWidget::CanvasWidget(model::Document* doc, QWidget* parent)
    : QRhiWidget(parent)
    , doc_(doc)
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);

    /* Fase 2b: backend gráfico da spec — Vulkan (§ viewport acelerado). */
    setApi(QRhiWidget::Api::Vulkan);
    connect(this, &QRhiWidget::renderFailed, this,
            [] { qWarning("Yarigai: sinal renderFailed() do QRhiWidget"); });

    /* O QRhi apresenta com y-down (Vulkan): sem o espelho o traço sai na
     * direção oposta à caneta (relato visual 15/12/2026 — Fase 2b-1). */
    setMirrorVertically(true);

    image_ = QImage(doc_->width(), doc_->height(), QImage::Format_RGBA8888);
    image_.fill(Qt::white);
    setFixedSize(doc_->width(), doc_->height());
}

CanvasWidget::~CanvasWidget()
{
    destroyGpu();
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

/* --- Recursos gráficos ---------------------------------------------------- */

void CanvasWidget::destroyGpu()
{
    delete ps_;
    ps_ = nullptr;
    delete srb_;
    srb_ = nullptr;
    delete ubo_buf_;
    ubo_buf_ = nullptr;
    delete sampler_;
    sampler_ = nullptr;
    delete tex_;
    tex_ = nullptr;
    tex_dirty_ = false;
}

void CanvasWidget::initialize(QRhiCommandBuffer* cb)
{
    Q_UNUSED(cb);
    if (gpu_state_ == GpuState::Ok) {
        return;
    }
    destroyGpu(); /* estado sujo de uma vida anterior (context loss) */

    QRhi* r = rhi();
    if (!r) {
        gpu_state_ = GpuState::Failed;
        return;
    }

    tex_ = r->newTexture(QRhiTexture::RGBA8, image_.size(), 1);
    sampler_ = r->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
                             QRhiSampler::None, QRhiSampler::ClampToEdge,
                             QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    ubo_buf_ = r->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                            sizeof(ubo_data_));
    srb_ = r->newShaderResourceBindings();

    if (!tex_ || !tex_->create() || !sampler_ || !sampler_->create() ||
        !ubo_buf_ || !ubo_buf_->create() || !srb_) {
        qWarning("Yarigai: falha ao alocar recursos QRhi — viewport em software");
        destroyGpu();
        gpu_state_ = GpuState::Failed;
        return;
    }

    srb_->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::VertexStage |
                   QRhiShaderResourceBinding::FragmentStage,
            ubo_buf_),
        QRhiShaderResourceBinding::sampledTexture(
            1, QRhiShaderResourceBinding::FragmentStage, tex_, sampler_),
    });
    if (!srb_->create()) {
        qWarning("Yarigai: falha ao criar o SRB — viewport em software");
        destroyGpu();
        gpu_state_ = GpuState::Failed;
        return;
    }

    tex_dirty_ = true; /* primeiro frame sube o composto atual */
    gpu_state_ = GpuState::Ok;
    qInfo() << "Yarigai: viewport QRhi ativo — backend" << r->backendName();
}

bool CanvasWidget::createPipeline()
{
    QRhi* r = rhi();
    if (!r || !renderTarget() || !srb_) {
        return false;
    }

    const QShader vs = loadShader("quad.vert.qsb");
    const QShader fs = loadShader("quad.frag.qsb");
    if (!vs.isValid() || !fs.isValid()) {
        return false;
    }

    ps_ = r->newGraphicsPipeline();
    ps_->setShaderStages({
        {QRhiShaderStage::Vertex, vs},
        {QRhiShaderStage::Fragment, fs},
    });
    QRhiVertexInputLayout vin; /* triângulo full-screen via gl_VertexIndex */
    ps_->setVertexInputLayout(vin);
    ps_->setShaderResourceBindings(srb_);
    ps_->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    ps_->setCullMode(QRhiGraphicsPipeline::None);

    if (!ps_->create()) {
        qWarning("Yarigai: falha ao criar o pipeline gráfico");
        delete ps_;
        ps_ = nullptr;
        return false;
    }
    return true;
}

void CanvasWidget::render(QRhiCommandBuffer* cb)
{
    if (gpu_state_ != GpuState::Ok) {
        return;
    }
    QRhi* r = rhi();
    if (!r || !renderTarget()) {
        return;
    }

    /* Resize/MSAA podem mudar o render pass — recria o pipeline. */
    if (ps_ && ps_->renderPassDescriptor() !=
                   renderTarget()->renderPassDescriptor()) {
        delete ps_;
        ps_ = nullptr;
    }
    if (!ps_ && !createPipeline()) {
        gpu_state_ = GpuState::Failed;
        return;
    }

    QRhiResourceUpdateBatch* batch = r->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_buf_, 0, sizeof(ubo_data_), ubo_data_);
    if (tex_dirty_) {
        batch->uploadTexture(
            tex_,
            QRhiTextureUploadDescription({
                QRhiTextureUploadEntry(
                    0, 0, QRhiTextureSubresourceUploadDescription(image_))}));
        tex_dirty_ = false;
    }

    cb->beginPass(renderTarget(), QColor(0.16f, 0.16f, 0.18f, 1.0f),
                  QRhiDepthStencilClearValue(), batch);
    cb->setGraphicsPipeline(ps_);
    cb->setShaderResources(srb_);
    const QSize px = renderTarget()->pixelSize();
    cb->setViewport(QRhiViewport(0.0f, 0.0f, static_cast<float>(px.width()),
                                 static_cast<float>(px.height())));
    cb->draw(3, 1); /* triângulo full-screen (sem vertex buffer) */
    cb->endPass();
}

void CanvasWidget::releaseResources()
{
    destroyGpu();
    gpu_state_ = GpuState::NotTried;
}

/* --- Pintura -------------------------------------------------------------- */

void CanvasWidget::softwarePaint()
{
    QPainter painter(this);
    painter.drawImage(0, 0, image_);
}

void CanvasWidget::paintEvent(QPaintEvent* ev)
{
    static bool first = true;
    if (first) {
        first = false;
        qInfo("Yarigai: primeiro paint — rhi=%p gpu_state=%d",
              static_cast<void*>(rhi()), static_cast<int>(gpu_state_));
    }
    drainEvents();
    doc_->compositeToRgba8(image_.bits(), image_.width(), image_.height());

    if (gpu_state_ == GpuState::Failed) {
        softwarePaint();
        return;
    }

    tex_dirty_ = true;
    QRhiWidget::paintEvent(ev);

    /* Device QRhi não nasceu (Vulkan ausente): cai para o QPainter. */
    if (rhi() == nullptr) {
        softwarePaint();
    }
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
