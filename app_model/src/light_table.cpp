/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Implementação das regras de Onion Skin (relativo ao cel / absoluto). */

#include "model/light_table.hpp"

#include <unordered_set>

namespace model {

float LightTable::opacityFor(int distance) const
{
    if (distance < 1) {
        return 0.0f;
    }
    if (settings.depth <= 1 || distance == 1) {
        return settings.near_opacity;
    }
    const float t = static_cast<float>(distance - 1) /
                    static_cast<float>(settings.depth - 1);
    const float clamped = t > 1.0f ? 1.0f : t;
    return settings.near_opacity +
           (settings.far_opacity - settings.near_opacity) * clamped;
}

std::vector<OnionFrame> LightTable::resolve(const XSheet& sheet,
                                            std::uint64_t track_id, int frame,
                                            std::uint64_t current_asset) const
{
    std::vector<OnionFrame> out;
    if (!settings.enabled || settings.depth < 1) {
        return out;
    }

    /* Desenhos já considerados: o corrente nunca é projetado (é a folha
     * atual) e duplicatas não são reapresentadas. */
    std::unordered_set<std::uint64_t> seen;
    seen.insert(current_asset);

    const int depth = settings.depth;

    if (settings.relative_to_cel) {
        /* Passado: caminha frame a frame para trás até achar N DISTINCTOS.
         * Holds são pulados — não consomem a janela (padrão japonês). */
        int found = 0;
        for (int f = frame - 1; f >= 0 && found < depth; f--) {
            const std::uint64_t id = sheet.assetAt(track_id, f);
            if (id == 0 || seen.count(id) != 0) {
                continue;
            }
            seen.insert(id);
            out.push_back(OnionFrame{id, ++found, true});
        }
        /* Futuro: caminha para a frente até N distintos. */
        found = 0;
        for (int f = frame + 1; f < sheet.frameCount() && found < depth; f++) {
            const std::uint64_t id = sheet.assetAt(track_id, f);
            if (id == 0 || seen.count(id) != 0) {
                continue;
            }
            seen.insert(id);
            out.push_back(OnionFrame{id, ++found, false});
        }
        return out;
    }

    /* Absoluto por frame: exatamente F−1..F−N e F+1..F+N (o conteúdo do
     * quadro, mesmo que seja um hold do desenho corrente — esse, porém,
     * é idêntico à folha atual e portanto ignorado). */
    for (int d = 1; d <= depth; d++) {
        const std::uint64_t prev = sheet.assetAt(track_id, frame - d);
        if (prev != 0 && seen.count(prev) == 0) {
            seen.insert(prev);
            out.push_back(OnionFrame{prev, d, true});
        }
        const std::uint64_t next = sheet.assetAt(track_id, frame + d);
        if (next != 0 && seen.count(next) == 0) {
            seen.insert(next);
            out.push_back(OnionFrame{next, d, false});
        }
    }
    return out;
}

} // namespace model
