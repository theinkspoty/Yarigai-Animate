/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Light Table (Mesa de Luz / Onion Skin) — spec §3.3.B.
 *
 * Dois modos:
 *  - RELATIVO AO CEL (padrão japonês): encontra os N desenhos DISTINTOS
 *    anteriores/posteriores no Cel Bank, ignorando por quantos quadros eles
 *    ficaram repetidos na X-Sheet (vital animando on twos/threes — um hold
 *    de 4 frames não "gasta" a janela de onion skin).
 *  - ABSOLUTO POR FRAME: mostra exatamente o conteúdo dos quadros
 *    F−1..F−N e F+1..F+N.
 *
 * A tintura (vermelho/magenta para o passado, azul/ciano para o futuro) e o
 * decaimento de opacidade são aplicados pelo compositor. Na Fase 2b (QRhi)
 * a mesma resolução alimenta o shader da GPU. */

#pragma once

#include "model/xsheet_timeline.hpp"

#include <cstdint>
#include <vector>

namespace model {

/* Um desenho a ser projetado como referência. */
struct OnionFrame {
    std::uint64_t asset_id = 0;
    int distance = 1; /* 1 = mais próximo do frame atual */
    bool past = true; /* true = passado, false = futuro  */
};

class LightTable {
public:
    struct Settings {
        bool enabled = false;
        bool relative_to_cel = true; /* false = absoluto por frame */
        int depth = 2;               /* N desenhos/quadros p/ cada lado */
        float near_opacity = 0.45f;  /* do mais próximo */
        float far_opacity = 0.15f;   /* do mais distante (decaimento) */
        /* Tintas (spec §3.3.B): passado = vermelho/magenta,
         * futuro = azul/ciano. */
        float past_tint[3] = {1.00f, 0.35f, 0.75f};
        float future_tint[3] = {0.30f, 0.85f, 1.00f};
    };

    Settings settings;

    /* Resolve a projeção para (track, frame) dado o desenho corrente.
     * Ordem: passado (mais próximo → mais distante), depois futuro. */
    std::vector<OnionFrame> resolve(const XSheet& sheet, std::uint64_t track_id,
                                    int frame, std::uint64_t current_asset) const;

    /* Opacidade com decaimento linear near → far por distância. */
    float opacityFor(int distance) const;
};

} // namespace model
