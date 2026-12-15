/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* X-Sheet — folha de exposição VERTICAL (spec §3.3.A + §3.4.D).
 *
 * Decisão de design v1.2: o tempo corre para baixo. Um XSheetTrack é uma
 * COLUNA da folha; `cells[f]` é a LINHA do frame f. Não existe timeline
 * horizontal no produto — o índice do vetor é o número do frame. */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace model {

/* Marca de exposição na célula (notação tradicional da folha). */
enum class CellMark : std::uint8_t {
    None = 0,
    Keyframe,   /* ● Genga — desenho-chave */
    InBetween,  /* ○ Douga — meio-termo    */
    Breakdown   /* subdivisão extra        */
};

/* Linha da folha: qual desenho (Cel Bank) está exposto neste frame. */
struct ExposureCell {
    std::uint64_t drawing_asset_id = 0; /* 0 = linha vazia */
    CellMark mark = CellMark::None;
    std::string action_memo;            /* anotação de direção/timing */
};

enum class TrackKind : std::uint8_t {
    AnimationFolder = 0,
    StaticRaster,
    PegGroup,
    Audio,
    Camera
};

/* COLUNA da X-Sheet (o "TimelineTrack" da spec §3.3.A). */
struct XSheetTrack {
    std::uint64_t track_id = 0;
    std::string name;               /* Ex: "Cel A", "BG_Sky", "Som" */
    TrackKind kind = TrackKind::AnimationFolder;
    double depth_z = 0.0;           /* paralaxe 2.5D (câmera, Fase 4) */
    std::vector<ExposureCell> cells; /* cells[f] = linha/frames f — o tempo desce */
};

class XSheet {
public:
    XSheet() = default;

    /* Adiciona uma coluna à direita da folha. */
    std::uint64_t newTrack(const std::string& name,
                           TrackKind kind = TrackKind::AnimationFolder);

    /* Expõe `asset` na célula (track, frame), estendendo a coluna se preciso. */
    void expose(std::uint64_t track_id, int frame, std::uint64_t asset_id,
                CellMark mark = CellMark::Keyframe);

    void clearCell(std::uint64_t track_id, int frame);
    void setMark(std::uint64_t track_id, int frame, CellMark mark);
    void setMemo(std::uint64_t track_id, int frame, std::string memo);

    /* 0 = célula vazia ou fora do alcance. */
    std::uint64_t assetAt(std::uint64_t track_id, int frame) const;
    const ExposureCell* cellAt(std::uint64_t track_id, int frame) const;

    /* Maior nº de frames expandido em qualquer coluna. */
    int frameCount() const;

    std::size_t trackCount() const { return tracks_.size(); }
    XSheetTrack* trackAt(std::size_t index);
    const XSheetTrack* trackAt(std::size_t index) const;
    XSheetTrack* findTrack(std::uint64_t track_id);
    const XSheetTrack* findTrack(std::uint64_t track_id) const;

private:
    XSheetTrack* mutableCell(std::uint64_t track_id, int frame);
    std::vector<XSheetTrack> tracks_;
};

} // namespace model
