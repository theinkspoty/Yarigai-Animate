/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Balde de tinta — spec §2 (linha 209) e §3.3: "Scanline Flood Fill com
 * fechamento morfológico de lacunas (Gap Closing) e expansão de +1px sob a
 * linha binária", lendo camadas de referência (Reference Layers) sem mesclar
 * traço e cor.
 *
 * Modelo de trabalho (Shiage/PaintMan style):
 *  - PAREDES (contornos): vêm da grade de REFERÊNCIA (line art em outra
 *    camada/desenho) quando fornecida; senão, da própria grade alvo.
 *  - Gap Closing: fecho morfológico (dilata → erode, raio configurável)
 *    sobre a máscara de paredes — lacunas de até 2·raio na linha não deixam
 *    a tinta escapar.
 *  - Expansão +1px: só quando a linha vem de OUTRA camada — pinta a tinta
 *    1px sob a linha binária (evita halo branco) sem danificar o traço.
 *
 * O fill é uma operação por clique (não é hot path de traço): usa buffers
 * densos transientes (spec §1.1 pilar 5 vale para stroke_update). */

#pragma once

extern "C" {
#include "core/tile_memory.h"
}

#include <cstddef>
#include <cstdint>

namespace model {

struct FillOptions {
    /* Tinta premultiplied RGBA16 (padrão: preto opaco). */
    std::uint16_t color[4] = {0u, 0u, 0u, 65535u};
    float opacity = 1.0f;
    /* Distância máxima por canal entre o pixel e a cor da semente. */
    int tolerance = 64;
    /* Raio do fechamento de lacunas em px (0 = desligado; teto 16). */
    int gap_radius = 4;
    /* Pinta +1px sob a linha (exige grade de referência diferente do alvo). */
    bool expand_under_line = true;
};

class FillTool {
public:
    /* Preenche a região conectada à semente em `target` usando `reference`
     * como contorno (nullptr = contorno próprio do alvo). Devolve o nº de
     * pixels modificados (0 = clique em parede/fora/faixa intolerável). */
    static std::size_t fill(YaTileGrid* target, const YaTileGrid* reference,
                            int w, int h, int seed_x, int seed_y,
                            const FillOptions& opts);
};

} // namespace model
