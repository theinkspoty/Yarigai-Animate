/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Rasterização de dabs em tiles RGBA16 premultiplied (spec §3.2.B.5).
 * A cobertura por linha é calculada em simd_kernels.c (AVX2 ou escalar —
 * saída bit-a-bit idêntica); aqui só a composição "over" inteira por pixel.
 * Nenhuma alocação: buffers na pilha — hot path seguro (§1.1 pilar 5). */

#include "brush_internal.h"
#include "core/tile_memory.h"
#include "simd_kernels.h"

#include <math.h>

/* over premultiplied: out = src + dst × (1 − sa) */
static inline uint16_t blend_over16(uint16_t dst, uint16_t src, uint16_t sa)
{
    uint32_t keep = ((uint32_t)dst * (0xFFFFu - (uint32_t)sa)) / 0xFFFFu;
    uint32_t out = (uint32_t)src + keep;
    return (uint16_t)(out > 0xFFFFu ? 0xFFFFu : out);
}

/* Hook de teste/debug: força o caminho escalar (o padrão é o vetorial
 * quando compilado com AVX2). */
static bool g_force_scalar = false;

void brush_set_simd_enabled(bool enabled)
{
    g_force_scalar = !enabled;
}

bool brush_is_simd_enabled(void)
{
    return ya_span_simd_available() && !g_force_scalar;
}

/* Compõe uma linha já rasterizada: span[] = {sr,sg,sb,sa} por pixel. */
static void blend_span(uint16_t* pixel0, const uint16_t* span, int32_t count)
{
    for (int32_t i = 0; i < count; i++) {
        const uint16_t sa = span[i * 4u + 3u];
        if (sa == 0) {
            continue;
        }
        uint16_t* p = pixel0 + (size_t)i * 4u;
        p[0] = blend_over16(p[0], span[i * 4u + 0u], sa);
        p[1] = blend_over16(p[1], span[i * 4u + 1u], sa);
        p[2] = blend_over16(p[2], span[i * 4u + 2u], sa);
        p[3] = blend_over16(p[3], sa, sa); /* alfa: src = sa */
    }
}

void ya_dab_rasterize(const BrushPreset* preset,
                      YaRGBA16 premul_color,
                      TileAcquireWriteFn cb,
                      void* user_ctx,
                      float x,
                      float y,
                      float radius,
                      float alpha01)
{
    if (alpha01 <= 0.0f || radius <= 0.0f || !cb) {
        return;
    }

    const float r2 = radius * radius;
    const float hardness = preset->hardness;
    const bool binary = preset->binary;
    const bool use_simd = brush_is_simd_enabled();

    /* Bounding box do dab em pixels do canvas. */
    int32_t min_x = (int32_t)floorf(x - radius);
    int32_t max_x = (int32_t)floorf(x + radius);
    int32_t min_y = (int32_t)floorf(y - radius);
    int32_t max_y = (int32_t)floorf(y + radius);

    /* Varre apenas os tiles tocados (spec §3.2.B.5). */
    int32_t tx0 = (int32_t)floorf((float)min_x / (float)YA_TILE_SIZE);
    int32_t tx1 = (int32_t)floorf((float)max_x / (float)YA_TILE_SIZE);
    int32_t ty0 = (int32_t)floorf((float)min_y / (float)YA_TILE_SIZE);
    int32_t ty1 = (int32_t)floorf((float)max_y / (float)YA_TILE_SIZE);

    uint16_t span[YA_SPAN_MAX_PIXELS * 4u];

    for (int32_t ty = ty0; ty <= ty1; ty++) {
        for (int32_t tx = tx0; tx <= tx1; tx++) {
            uint16_t* tile = cb(user_ctx, tx, ty, true);
            if (!tile) {
                continue;
            }
            const int32_t origin_x = tx * (int32_t)YA_TILE_SIZE;
            const int32_t origin_y = ty * (int32_t)YA_TILE_SIZE;

            int32_t ix0 = min_x < origin_x ? origin_x : min_x;
            int32_t ix1 = max_x > origin_x + 127 ? origin_x + 127 : max_x;
            int32_t iy0 = min_y < origin_y ? origin_y : min_y;
            int32_t iy1 = max_y > origin_y + 127 ? origin_y + 127 : max_y;

            for (int32_t iy = iy0; iy <= iy1; iy++) {
                const int32_t count = ix1 - ix0 + 1;
                if (use_simd) {
#ifdef __AVX2__
                    ya_span_avx2(x, y, r2, hardness, binary, alpha01,
                                 premul_color, ix0, ix1, iy, span);
#else
                    ya_span_scalar(x, y, r2, hardness, binary, alpha01,
                                   premul_color, ix0, ix1, iy, span);
#endif
                } else {
                    ya_span_scalar(x, y, r2, hardness, binary, alpha01,
                                   premul_color, ix0, ix1, iy, span);
                }
                uint16_t* row = tile + (size_t)(iy - origin_y) * YA_TILE_SIZE * 4u;
                blend_span(row + (size_t)(ix0 - origin_x) * 4u, span, count);
            }
        }
    }
}
