/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Implementação da X-Sheet vertical (colunas = tracks, linhas = frames). */

#include "model/xsheet_timeline.hpp"

#include <utility>

namespace model {

namespace {
constexpr int kMaxFrames = 1000000; /* teto de sanidade da folha */
}

std::uint64_t XSheet::newTrack(const std::string& name, TrackKind kind)
{
    XSheetTrack track;
    track.track_id = static_cast<std::uint64_t>(tracks_.size()) + 1u;
    track.name = name;
    track.kind = kind;
    tracks_.push_back(std::move(track));
    return tracks_.back().track_id;
}

XSheetTrack* XSheet::mutableCell(std::uint64_t track_id, int frame)
{
    if (frame < 0 || frame >= kMaxFrames) {
        return nullptr;
    }
    XSheetTrack* track = findTrack(track_id);
    if (!track) {
        return nullptr;
    }
    if (static_cast<std::size_t>(frame) >= track->cells.size()) {
        track->cells.resize(static_cast<std::size_t>(frame) + 1u);
    }
    return track;
}

void XSheet::expose(std::uint64_t track_id, int frame, std::uint64_t asset_id,
                    CellMark mark)
{
    XSheetTrack* track = mutableCell(track_id, frame);
    if (!track || asset_id == 0) {
        return;
    }
    ExposureCell& cell = track->cells[static_cast<std::size_t>(frame)];
    cell.drawing_asset_id = asset_id;
    cell.mark = mark;
}

void XSheet::clearCell(std::uint64_t track_id, int frame)
{
    XSheetTrack* track = mutableCell(track_id, frame);
    if (!track || frame < 0 ||
        static_cast<std::size_t>(frame) >= track->cells.size()) {
        return;
    }
    track->cells[static_cast<std::size_t>(frame)] = ExposureCell{};
}

void XSheet::setMark(std::uint64_t track_id, int frame, CellMark mark)
{
    XSheetTrack* track = mutableCell(track_id, frame);
    if (!track || frame < 0 ||
        static_cast<std::size_t>(frame) >= track->cells.size()) {
        return;
    }
    track->cells[static_cast<std::size_t>(frame)].mark = mark;
}

void XSheet::setMemo(std::uint64_t track_id, int frame, std::string memo)
{
    XSheetTrack* track = mutableCell(track_id, frame);
    if (!track || frame < 0 ||
        static_cast<std::size_t>(frame) >= track->cells.size()) {
        return;
    }
    track->cells[static_cast<std::size_t>(frame)].action_memo = std::move(memo);
}

std::uint64_t XSheet::assetAt(std::uint64_t track_id, int frame) const
{
    const ExposureCell* cell = cellAt(track_id, frame);
    return cell ? cell->drawing_asset_id : 0u;
}

const ExposureCell* XSheet::cellAt(std::uint64_t track_id, int frame) const
{
    if (frame < 0) {
        return nullptr;
    }
    const XSheetTrack* track = findTrack(track_id);
    if (!track || static_cast<std::size_t>(frame) >= track->cells.size()) {
        return nullptr;
    }
    return &track->cells[static_cast<std::size_t>(frame)];
}

int XSheet::frameCount() const
{
    std::size_t max_cells = 0;
    for (const XSheetTrack& track : tracks_) {
        if (track.cells.size() > max_cells) {
            max_cells = track.cells.size();
        }
    }
    return static_cast<int>(max_cells);
}

XSheetTrack* XSheet::trackAt(std::size_t index)
{
    return index < tracks_.size() ? &tracks_[index] : nullptr;
}

const XSheetTrack* XSheet::trackAt(std::size_t index) const
{
    return index < tracks_.size() ? &tracks_[index] : nullptr;
}

XSheetTrack* XSheet::findTrack(std::uint64_t track_id)
{
    for (XSheetTrack& track : tracks_) {
        if (track.track_id == track_id) {
            return &track;
        }
    }
    return nullptr;
}

const XSheetTrack* XSheet::findTrack(std::uint64_t track_id) const
{
    for (const XSheetTrack& track : tracks_) {
        if (track.track_id == track_id) {
            return &track;
        }
    }
    return nullptr;
}

} // namespace model
