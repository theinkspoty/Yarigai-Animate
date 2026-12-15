/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Camada 3: Documento — ponte entre a UI e as camadas core/brush.
 * Sem Qt: só tipos C/C++ (spec §1.1 pilar 1).
 *
 * Fase 3: Cel Bank (desenhos únicos) + X-Sheet vertical (spec §3.3.A/§3.4.D).
 * O documento NÃO é um canvas único: cada desenho (DrawingAsset) tem sua
 * própria grade de tiles e a folha de exposição referencia por ID — pintar
 * no frame 1 e no frame 3 do mesmo desenho é PINTAR NO MESMO BANCO DE
 * PIXELS (on twos/threes sem duplicação de RAM, pilar 4). */

#pragma once

#include "model/fill_tool.hpp"
#include "model/light_table.hpp"
#include "model/undo_stack.hpp"
#include "model/xsheet_timeline.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "brush/brush_engine.h"
#include "core/telemetry.h"
#include "core/tile_memory.h"
}

namespace model {

/* Desenho único do Cel Bank — armazenado UMA vez (spec §3.3.A). */
struct DrawingAsset {
    std::uint64_t asset_id = 0;
    std::string label;      /* rótulo exibido na X-Sheet: "1", "2", "2A" */
    YaTileGrid* grid = nullptr; /* pixels 16-bit no pool compartilhado   */
};

class Document {
public:
    Document(int width, int height);
    ~Document();

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    /* Ciclo do traço (estágio 2a: entrada direta; 2b: via Ring Buffer).
     * A tinta vai para o desenho EXPPOSTO no (track ativo × frame atual);
     * célula vazia cria e expõe automaticamente um desenho novo. */
    void beginStroke(float x, float y, float pressure, double timestamp);
    void strokeTo(float x, float y, float pressure, double timestamp);
    void endStroke();
    bool strokeActive() const { return active_; }

    /* Compõe a X-Sheet do frame atual sobre fundo branco em RGBA8888
     * (display-only; exportação usa o pipeline 16-bit da Fase 4). */
    void compositeToRgba8(std::uint8_t* out, int w, int h) const;

    /* ------------------------- Cel Bank + X-Sheet (Fase 3) --------------- */
    std::uint64_t newDrawing(const std::string& label);
    std::uint64_t newTrack(const std::string& name,
                           TrackKind kind = TrackKind::AnimationFolder);
    void expose(std::uint64_t track_id, int frame, std::uint64_t asset_id,
                CellMark mark = CellMark::Keyframe);
    std::uint64_t assetAt(std::uint64_t track_id, int frame) const;

    void setFrame(int frame);
    int frame() const { return frame_; }
    int frameCount() const { return xsheet_.frameCount(); }
    void setActiveTrack(std::uint64_t track_id) { active_track_ = track_id; }
    std::uint64_t activeTrack() const { return active_track_; }

    XSheet& xsheet() { return xsheet_; }
    const XSheet& xsheet() const { return xsheet_; }
    DrawingAsset* findAsset(std::uint64_t asset_id);
    const DrawingAsset* findAsset(std::uint64_t asset_id) const;
    std::size_t assetCount() const { return assets_.size(); }

    /* Mesa de luz / onion skin (spec §3.3.B). */
    LightTable& lightTable() { return light_; }
    const LightTable& lightTable() const { return light_; }

    /* ---------------- Edição estrutural da X-Sheet (com undo) -------------
     * Cada operação registra um SheetSnapshot (folha + rótulos) ANTES da
     * mutação e devolve false se nada mudou (sem entrada fantasma). */
    bool exposeU(std::uint64_t track_id, int frame, std::uint64_t asset_id,
                 CellMark mark = CellMark::Keyframe);
    bool clearCellU(std::uint64_t track_id, int frame);
    bool setMarkU(std::uint64_t track_id, int frame, CellMark mark);
    bool renameAsset(std::uint64_t asset_id, const std::string& label);
    /* Cria um desenho novo e o expõe na célula (1 passo para a UI). */
    std::uint64_t newDrawingAt(std::uint64_t track_id, int frame);

    /* Ids dos desenhos em ordem numérica (menus da UI). */
    std::vector<std::uint64_t> assetIds() const;

    /* Balde de tinta (spec §2 linha 209): preenche a região conectada à
     * semente do desenho exposto no (coluna × frame) atual, com Gap
     * Closing. Devolve pixels modificados (0 = clique na linha). */
    std::size_t fillAt(int x, int y, const FillOptions& opts = FillOptions{});

    /* --------------------- Histórico Copy-on-Write (§3.4) ---------------- */
    bool undo();
    bool redo();
    bool canUndo() const { return undo_.canUndo(); }
    bool canRedo() const { return undo_.canRedo(); }
    void clearHistory() { undo_.clear(); }
    std::size_t undoStoredBytes() const { return undo_.storedBytes(); }

    int width() const { return w_; }
    int height() const { return h_; }

    /* Preset corrente (a UI pode ajustar entre traços). */
    BrushPreset& preset() { return preset_; }

private:
    static std::uint16_t* acquireCb(void* ctx, std::int32_t tx, std::int32_t ty,
                                    bool create_if_empty);
    void fillPoint(StrokePoint& p, float x, float y, float pressure,
                   double timestamp) const;
    /* Desenho exposto no (track ativo × frame atual); cria e expõe se vazio. */
    DrawingAsset* resolveTarget();
    /* Snapshot estrutural antes de uma edição da folha (nullptr em OOM). */
    SheetSnapshot* snapshotSheet() const;
    void applySnapshot(const SheetSnapshot& s);
    bool pushSheetUndo(); /* snapshot + push; false = OOM (não mutar)        */
    void compositeGrid(const YaTileGrid* grid, std::uint8_t* out, int w,
                       int h) const;
    /* Compõe com tintura + atenuação da Light Table (§3.3.B). */
    void compositeGridTinted(const YaTileGrid* grid, std::uint8_t* out, int w,
                             int h, const float tint[3], float opacity) const;

    YaTilePool* pool_ = nullptr;
    BrushEngine* engine_ = nullptr;
    BrushPreset preset_{};
    UndoStack undo_{};
    LightTable light_{};

    std::unordered_map<std::uint64_t, DrawingAsset> assets_;
    XSheet xsheet_;
    std::uint64_t next_asset_id_ = 1;
    int next_auto_label_ = 1;
    int frame_ = 0;
    std::uint64_t active_track_ = 0;

    bool active_ = false;
    int w_ = 0;
    int h_ = 0;
};

} // namespace model
