/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Implementação do Documento: Cel Bank + X-Sheet vertical + brush engine
 * + histórico CoW + composição do frame atual. */

#include "model/document.hpp"

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

namespace model {

namespace {
constexpr int kTile = static_cast<int>(YA_TILE_SIZE);
}

Document::Document(int width, int height)
    : w_(width), h_(height)
{
    pool_ = ya_pool_create();
    engine_ = brush_engine_create();

    brush_preset_init_defaults(&preset_);
    preset_.size = 6.0f;      /* lápis fino de genga */
    preset_.hardness = 0.85f;
    preset_.ema_alpha = 0.25f;      /* leve estabilização de tremor */
    preset_.taper_start_dabs = 6.0f;    /* afine de entrada (anexo §1.4)  */
    preset_.post_correction_tol = 0.5f; /* RDP no PenUp (spec §3.2.B.3)   */

    /* Folha inicial: 1 coluna "Cel A", desenho "1" exposto no frame 0. */
    active_track_ = xsheet_.newTrack("Cel A");
    const std::uint64_t first = newDrawing(std::to_string(next_auto_label_++));
    xsheet_.expose(active_track_, 0, first);
}

Document::~Document()
{
    if (active_) {
        brush_stroke_end(engine_);
        active_ = false;
    }
    brush_engine_destroy(engine_);
    undo_.clear();                    /* solta snapshots (refs dos tiles) */
    for (auto& entry : assets_) {     /* cada desenho solta sua grade     */
        ya_grid_destroy(entry.second.grid);
    }
    assets_.clear();
    ya_pool_destroy(pool_);
}

std::uint16_t* Document::acquireCb(void* ctx, std::int32_t tx, std::int32_t ty,
                                   bool create_if_empty)
{
    return ya_grid_acquire_write(static_cast<YaTileGrid*>(ctx), tx, ty,
                                 create_if_empty);
}

void Document::fillPoint(StrokePoint& p, float x, float y, float pressure,
                         double timestamp) const
{
    p.x = x;
    p.y = y;
    p.pressure = pressure;
    p.tilt_x = 0.0f;
    p.tilt_y = 0.0f;
    p.rotation = 0.0f;
    p.timestamp = timestamp;
}

/* ------------------------------------------------------------- Cel Bank --- */

std::uint64_t Document::newDrawing(const std::string& label)
{
    DrawingAsset asset;
    asset.asset_id = next_asset_id_++;
    asset.label = label;
    asset.grid = ya_grid_create(pool_);
    if (!asset.grid) {
        return 0;
    }
    const std::uint64_t id = asset.asset_id;
    assets_.emplace(id, std::move(asset));
    return id;
}

std::uint64_t Document::newTrack(const std::string& name, TrackKind kind)
{
    return xsheet_.newTrack(name, kind);
}

void Document::expose(std::uint64_t track_id, int frame, std::uint64_t asset_id,
                      CellMark mark)
{
    xsheet_.expose(track_id, frame, asset_id, mark);
}

std::uint64_t Document::assetAt(std::uint64_t track_id, int frame) const
{
    return xsheet_.assetAt(track_id, frame);
}

/* ------------------------------------ Edição estrutural (com undo) -------- */

SheetSnapshot* Document::snapshotSheet() const
{
    auto* snap = new (std::nothrow) SheetSnapshot();
    if (!snap) {
        return nullptr;
    }
    snap->sheet = xsheet_;
    snap->labels.reserve(assets_.size());
    for (const auto& [id, asset] : assets_) {
        snap->labels.emplace_back(id, asset.label);
    }
    return snap;
}

void Document::applySnapshot(const SheetSnapshot& s)
{
    xsheet_ = s.sheet;
    for (const auto& [id, label] : s.labels) {
        if (DrawingAsset* asset = findAsset(id)) {
            asset->label = label;
        }
    }
    /* Desenhos criados DEPOIS do snapshot e nunca expostos são órfãos
     * inofensivos (banco é append-only nesta fase — ver roadmap). */
}

bool Document::pushSheetUndo()
{
    return undo_.pushSheet(snapshotSheet());
}

bool Document::exposeU(std::uint64_t track_id, int frame,
                       std::uint64_t asset_id, CellMark mark)
{
    if (!findAsset(asset_id)) {
        return false;
    }
    const ExposureCell* cell = xsheet_.cellAt(track_id, frame);
    if (cell && cell->drawing_asset_id == asset_id && cell->mark == mark) {
        return false; /* nada mudaria */
    }
    if (!pushSheetUndo()) {
        return false;
    }
    xsheet_.expose(track_id, frame, asset_id, mark);
    return true;
}

bool Document::clearCellU(std::uint64_t track_id, int frame)
{
    const ExposureCell* cell = xsheet_.cellAt(track_id, frame);
    if (!cell || (cell->drawing_asset_id == 0 &&
                  cell->mark == CellMark::None && cell->action_memo.empty())) {
        return false; /* já vazia */
    }
    if (!pushSheetUndo()) {
        return false;
    }
    xsheet_.clearCell(track_id, frame);
    return true;
}

bool Document::setMarkU(std::uint64_t track_id, int frame, CellMark mark)
{
    const ExposureCell* cell = xsheet_.cellAt(track_id, frame);
    if (!cell || cell->mark == mark) {
        return false;
    }
    if (!pushSheetUndo()) {
        return false;
    }
    xsheet_.setMark(track_id, frame, mark);
    return true;
}

bool Document::renameAsset(std::uint64_t asset_id, const std::string& label)
{
    DrawingAsset* asset = findAsset(asset_id);
    if (!asset || asset->label == label) {
        return false;
    }
    if (!pushSheetUndo()) {
        return false;
    }
    asset->label = label;
    return true;
}

std::uint64_t Document::newDrawingAt(std::uint64_t track_id, int frame)
{
    /* Snapshot ANTES de criar: desfazer remove a exposição (o desenho
     * vazio permanece no Cel Bank — banco append-only nesta fase). */
    (void)pushSheetUndo();
    const std::uint64_t id = newDrawing(std::to_string(next_auto_label_++));
    if (id == 0) {
        return 0;
    }
    xsheet_.expose(track_id, frame, id);
    return id;
}

std::vector<std::uint64_t> Document::assetIds() const
{
    std::vector<std::uint64_t> ids;
    ids.reserve(assets_.size());
    for (const auto& [id, asset] : assets_) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

void Document::setFrame(int frame)
{
    frame_ = frame < 0 ? 0 : frame;
}

DrawingAsset* Document::findAsset(std::uint64_t asset_id)
{
    auto it = assets_.find(asset_id);
    return it == assets_.end() ? nullptr : &it->second;
}

const DrawingAsset* Document::findAsset(std::uint64_t asset_id) const
{
    auto it = assets_.find(asset_id);
    return it == assets_.end() ? nullptr : &it->second;
}

DrawingAsset* Document::resolveTarget()
{
    const std::uint64_t exposed = xsheet_.assetAt(active_track_, frame_);
    if (exposed != 0) {
        if (DrawingAsset* asset = findAsset(exposed)) {
            return asset;
        }
    }
    /* Célula vazia: cria e expõe um desenho novo (como no OpenToonz,
     * desenho feito direto na folha é exposto automaticamente). */
    const std::uint64_t id =
        newDrawing(std::to_string(next_auto_label_++));
    if (id == 0) {
        return nullptr;
    }
    xsheet_.expose(active_track_, frame_, id);
    return findAsset(id);
}

/* ---------------------------------------------------------- Traço --------- */

void Document::beginStroke(float x, float y, float pressure, double timestamp)
{
    if (active_) {
        brush_stroke_end(engine_);
    }
    DrawingAsset* target = resolveTarget();
    if (!target) {
        return;
    }
    /* Snapshot CoW do DESENHO alvo ANTES da primeira escrita (1 nível/traço). */
    undo_.push(target->grid, target->asset_id);
    brush_stroke_begin(engine_, &preset_, &Document::acquireCb, target->grid);
    active_ = true;

    StrokePoint p;
    fillPoint(p, x, y, pressure, timestamp);
    brush_stroke_update(engine_, &p);
}

void Document::strokeTo(float x, float y, float pressure, double timestamp)
{
    if (!active_) {
        return;
    }
    StrokePoint p;
    fillPoint(p, x, y, pressure, timestamp);
    brush_stroke_update(engine_, &p);
}

void Document::endStroke()
{
    if (!active_) {
        return;
    }
    brush_stroke_end(engine_);
    active_ = false;
}

/* ----------------------------------------------------- Undo / Redo -------- */

bool Document::undo()
{
    if (active_) {
        endStroke(); /* nunca desfazer no meio de um traço */
    }
    if (!undo_.canUndo()) {
        return false;
    }
    const UndoEntry before = undo_.popUndo();

    /* Entrada ESTRUTURAL: troca a folha+ rótulos pelo snapshot (estado
     * ANTES); o estado atual vai para o ramo de Refazer. */
    if (before.kind == UndoKind::Sheet) {
        auto* current = new (std::nothrow) SheetSnapshot();
        if (!current) {
            undo_.pushUndoOwned(before); /* devolve: não perder histórico */
            return false;
        }
        current->sheet = xsheet_;
        current->labels.reserve(assets_.size());
        for (const auto& [id, asset] : assets_) {
            current->labels.emplace_back(id, asset.label);
        }
        applySnapshot(*before.sheet);
        delete before.sheet;
        undo_.pushRedoOwned(UndoEntry{nullptr, 0, UndoKind::Sheet, current});
        return true;
    }

    DrawingAsset* asset = findAsset(before.owner);
    if (!asset || !asset->grid) {
        /* Dono sumiu do Cel Bank: descarta a entrada órfã. */
        ya_grid_destroy(before.grid);
        return false;
    }
    /* Estado DEPOIS da edição vai para o ramo de Refazer; o snapshot
     * (estado ANTES) assume a grade do desenho — troca em O(1). */
    undo_.pushRedoOwned(UndoEntry{asset->grid, asset->asset_id});
    asset->grid = before.grid;
    return true;
}

bool Document::redo()
{
    if (active_) {
        endStroke();
    }
    if (!undo_.canRedo()) {
        return false;
    }
    const UndoEntry after = undo_.popRedo();

    if (after.kind == UndoKind::Sheet) {
        auto* current = new (std::nothrow) SheetSnapshot();
        if (!current) {
            undo_.pushRedoOwned(after);
            return false;
        }
        current->sheet = xsheet_;
        current->labels.reserve(assets_.size());
        for (const auto& [id, asset] : assets_) {
            current->labels.emplace_back(id, asset.label);
        }
        applySnapshot(*after.sheet);
        delete after.sheet;
        undo_.pushUndoOwned(UndoEntry{nullptr, 0, UndoKind::Sheet, current});
        return true;
    }

    DrawingAsset* asset = findAsset(after.owner);
    if (!asset || !asset->grid) {
        ya_grid_destroy(after.grid);
        return false;
    }
    undo_.pushUndoOwned(UndoEntry{asset->grid, asset->asset_id});
    asset->grid = after.grid;
    return true;
}

/* ----------------------------------------------------- Balde de tinta ----- */

std::size_t Document::fillAt(int x, int y, const FillOptions& opts)
{
    if (active_) {
        endStroke(); /* nunca preencher no meio de um traço */
    }
    if (x < 0 || y < 0 || x >= w_ || y >= h_) {
        return 0;
    }
    DrawingAsset* target = resolveTarget(); /* auto-expõe se célula vazia */
    if (!target) {
        return 0;
    }
    /* Clique na própria linha (parede): não empurra snapshot — senão o
     * histórico ganharia uma entrada que não muda nada. */
    {
        std::uint16_t seed[4] = {0, 0, 0, 0};
        const std::uint16_t* px =
            ya_grid_peek_pixels(target->grid,
                                static_cast<std::int32_t>(x / kTile),
                                static_cast<std::int32_t>(y / kTile));
        if (px) {
            const int lx = x % kTile;
            const int ly = y % kTile;
            const std::uint16_t* s =
                &px[(static_cast<std::size_t>(ly) * kTile + lx) * 4u];
            seed[0] = s[0];
            seed[1] = s[1];
            seed[2] = s[2];
            seed[3] = s[3];
        }
        if (seed[3] > 32768u) {
            return 0;
        }
    }
    /* Snapshot CoW antes da mutação (1 nível de undo por preenchimento). */
    undo_.push(target->grid, target->asset_id);
    /* Sem sub-camadas ainda (Fase 3): o próprio desenho faz de contorno —
     * a leitura de camada de REFERÊNCIA já é suportada pelo FillTool
     * (testada) e será ligada às sub-camadas (§3.3.A SubLayerNode) na
     * próxima etapa. */
    return FillTool::fill(target->grid, nullptr, w_, h_, x, y, opts);
}

/* ----------------------------------------------------- Composição --------- */

void Document::compositeGrid(const YaTileGrid* grid, std::uint8_t* out, int w,
                             int h) const
{
    const int tiles_x = (w + kTile - 1) / kTile;
    const int tiles_y = (h + kTile - 1) / kTile;

    for (int ty = 0; ty < tiles_y; ty++) {
        for (int tx = 0; tx < tiles_x; tx++) {
            const std::uint16_t* tile =
                ya_grid_peek_pixels(grid, static_cast<std::int32_t>(tx),
                                    static_cast<std::int32_t>(ty));
            if (!tile) {
                continue;
            }
            for (int y = 0; y < kTile; y++) {
                const int cy = ty * kTile + y;
                if (cy >= h) {
                    break;
                }
                for (int x = 0; x < kTile; x++) {
                    const int cx = tx * kTile + x;
                    if (cx >= w) {
                        break;
                    }
                    const std::uint16_t* s =
                        &tile[(static_cast<std::size_t>(y) * kTile + x) * 4u];
                    std::uint8_t* d =
                        &out[(static_cast<std::size_t>(cy) * w + cx) * 4u];

                    /* Composite premultiplied sobre o que já está no buffer
                     * (fantasma da Light Table, colunas anteriores):
                     * out = src + (1 − a)·dst. Só pinta o que existe. */
                    const std::uint32_t inv = 65535u - s[3];
                    const std::uint32_t dst_r =
                        static_cast<std::uint32_t>(d[0]) << 8;
                    const std::uint32_t dst_g =
                        static_cast<std::uint32_t>(d[1]) << 8;
                    const std::uint32_t dst_b =
                        static_cast<std::uint32_t>(d[2]) << 8;

                    std::uint32_t r =
                        s[0] + static_cast<std::uint32_t>(
                                   (static_cast<std::uint64_t>(dst_r) * inv) >> 16);
                    std::uint32_t g =
                        s[1] + static_cast<std::uint32_t>(
                                   (static_cast<std::uint64_t>(dst_g) * inv) >> 16);
                    std::uint32_t b =
                        s[2] + static_cast<std::uint32_t>(
                                   (static_cast<std::uint64_t>(dst_b) * inv) >> 16);
                    if (r > 65535u) r = 65535u;
                    if (g > 65535u) g = 65535u;
                    if (b > 65535u) b = 65535u;

                    d[0] = static_cast<std::uint8_t>(r >> 8);
                    d[1] = static_cast<std::uint8_t>(g >> 8);
                    d[2] = static_cast<std::uint8_t>(b >> 8);
                    d[3] = 255u;
                }
            }
        }
    }
}

void Document::compositeGridTinted(const YaTileGrid* grid, std::uint8_t* out,
                                   int w, int h, const float tint[3],
                                   float opacity) const
{
    if (opacity <= 0.0f) {
        return;
    }
    const int tiles_x = (w + kTile - 1) / kTile;
    const int tiles_y = (h + kTile - 1) / kTile;

    for (int ty = 0; ty < tiles_y; ty++) {
        for (int tx = 0; tx < tiles_x; tx++) {
            const std::uint16_t* tile =
                ya_grid_peek_pixels(grid, static_cast<std::int32_t>(tx),
                                    static_cast<std::int32_t>(ty));
            if (!tile) {
                continue;
            }
            for (int y = 0; y < kTile; y++) {
                const int cy = ty * kTile + y;
                if (cy >= h) {
                    break;
                }
                for (int x = 0; x < kTile; x++) {
                    const int cx = tx * kTile + x;
                    if (cx >= w) {
                        break;
                    }
                    const std::uint16_t* s =
                        &tile[(static_cast<std::size_t>(y) * kTile + x) * 4u];
                    std::uint8_t* d =
                        &out[(static_cast<std::size_t>(cy) * w + cx) * 4u];

                    /* Atenuação da alfa: a' = a · opacity. A referência vira
                     * uma SILHUETA na cor da tinta (fantasma): rgb' = tinta·a'
                     * (premuliplicado consistente — tinta preta do desenho
                     * não pode anular a tintura, senão o ghost fica cinza). */
                    const std::uint32_t a =
                        static_cast<std::uint32_t>(s[3] * opacity);
                    const std::uint32_t r =
                        static_cast<std::uint32_t>(tint[0] * a);
                    const std::uint32_t g =
                        static_cast<std::uint32_t>(tint[1] * a);
                    const std::uint32_t b =
                        static_cast<std::uint32_t>(tint[2] * a);
                    const std::uint32_t inv = 65535u - a;

                    const std::uint32_t dst_r =
                        static_cast<std::uint32_t>(d[0]) << 8;
                    const std::uint32_t dst_g =
                        static_cast<std::uint32_t>(d[1]) << 8;
                    const std::uint32_t dst_b =
                        static_cast<std::uint32_t>(d[2]) << 8;

                    std::uint32_t or8 = r + ((dst_r * inv) >> 16);
                    std::uint32_t og8 = g + ((dst_g * inv) >> 16);
                    std::uint32_t ob8 = b + ((dst_b * inv) >> 16);
                    if (or8 > 65535u) or8 = 65535u;
                    if (og8 > 65535u) og8 = 65535u;
                    if (ob8 > 65535u) ob8 = 65535u;

                    d[0] = static_cast<std::uint8_t>(or8 >> 8);
                    d[1] = static_cast<std::uint8_t>(og8 >> 8);
                    d[2] = static_cast<std::uint8_t>(ob8 >> 8);
                    d[3] = 255u;
                }
            }
        }
    }
}

void Document::compositeToRgba8(std::uint8_t* out, int w, int h) const
{
    /* Fundo branco opaco (RGBA8888). */
    std::memset(out, 0xFF, static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u);

    /* Light Table (§3.3.B): primeiro as referências tingidas (sob a folha
     * atual), passado da esquerda para a direita do vetor: desenha do mais
     * distante para o mais próximo. */
    if (light_.settings.enabled) {
        const std::uint64_t current =
            xsheet_.assetAt(active_track_, frame_);
        const std::vector<OnionFrame> onion =
            light_.resolve(xsheet_, active_track_, frame_, current);
        /* Passado foi empurrado mais próximo primeiro → inverte; futuro
         * idem (desenha o distante por baixo). */
        for (auto it = onion.rbegin(); it != onion.rend(); ++it) {
            if (!it->past) {
                continue;
            }
            const DrawingAsset* asset = findAsset(it->asset_id);
            if (asset && asset->grid) {
                compositeGridTinted(asset->grid, out, w, h,
                                    light_.settings.past_tint,
                                    light_.opacityFor(it->distance));
            }
        }
        for (auto it = onion.rbegin(); it != onion.rend(); ++it) {
            if (it->past) {
                continue;
            }
            const DrawingAsset* asset = findAsset(it->asset_id);
            if (asset && asset->grid) {
                compositeGridTinted(asset->grid, out, w, h,
                                    light_.settings.future_tint,
                                    light_.opacityFor(it->distance));
            }
        }
    }

    /* Compõe as colunas da folha da primeira (fundo) para a última.
     * Um mesmo desenho exposto em várias colunas compõe UMA vez. */
    std::vector<std::uint64_t> seen;
    seen.reserve(xsheet_.trackCount());

    for (std::size_t i = 0; i < xsheet_.trackCount(); i++) {
        const XSheetTrack* track = xsheet_.trackAt(i);
        if (!track) {
            continue;
        }
        const std::uint64_t id = xsheet_.assetAt(track->track_id, frame_);
        if (id == 0) {
            continue;
        }
        bool dup = false;
        for (std::uint64_t s : seen) {
            if (s == id) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        seen.push_back(id);

        const DrawingAsset* asset = findAsset(id);
        if (asset && asset->grid) {
            compositeGrid(asset->grid, out, w, h);
        }
    }
}

} // namespace model
