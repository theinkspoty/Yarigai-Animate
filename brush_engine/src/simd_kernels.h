/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Kernels vetoriais de rasterização de dab (spec §3.2.B.5):
 *   - ya_span_scalar : referência C (fallback e gabarito de paridade)
 *   - ya_span_avx2   : intrínsecas AVX2 (8 pixels float por instrução)
 *
 * CONTRATO DE PARIDADE: ambas as rotinas produzem saída idêntica bit-a-bit
 * (mesma ordem de operações IEEE-754 single, sem FMA, sem contracção —
 * ver -ffp-contract=off no CMakeLists do módulo). O teste brush.simd_parity
 * compara os dois caminhos com memcmp.
 *
 * Entrada: linha de pixels [ix0..ix1] no canvas (centro do pixel = +0.5).
 * Saída:   4 × uint16 por pixel (sr, sg, sb, sa) já com alfa aplicado. */

#ifndef YARIGAI_BRUSH_SIMD_KERNELS_H
#define YARIGAI_BRUSH_SIMD_KERNELS_H

#include "core/types.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Largura máxima de uma linha por tile (128 px) — o chamador clipa. */
#define YA_SPAN_MAX_PIXELS 128u

void ya_span_scalar(float x, float y, float r2, float hardness, bool binary,
                    float alpha01, YaRGBA16 premul,
                    int32_t ix0, int32_t ix1, int32_t iy, uint16_t* out);

#ifdef __AVX2__
void ya_span_avx2(float x, float y, float r2, float hardness, bool binary,
                  float alpha01, YaRGBA16 premul,
                  int32_t ix0, int32_t ix1, int32_t iy, uint16_t* out);
#endif

/* true se o binário tem AVX2 e o caminho vetorial está habilitado. */
bool ya_span_simd_available(void);

#ifdef __cplusplus
}
#endif

#endif /* YARIGAI_BRUSH_SIMD_KERNELS_H */
