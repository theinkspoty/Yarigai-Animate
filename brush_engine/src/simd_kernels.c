/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Kernels vetoriais de rasterização (spec §3.2.B.5, "AVX2 / NEON Vector
 * Kernels"). Referência escalar + caminho AVX2 com SAÍDA IDÊNTICA BIT-A-BIT:
 * mesmas operações IEEE-754 single na mesma ordem, sem FMA e sem contracção
 * de ponto flutuante (-ffp-contract=off no build do módulo). O teste
 * brush.simd_parity garante a paridade com memcmp. */

#include "simd_kernels.h"

#include <math.h>

#ifdef __AVX2__
#include <immintrin.h>
#endif

/* ------------------------------------------------------- Disposição ------ */
/* linha vetorial → out[(ix-ix0)*4 + {0=r,1=g,2=b,3=a}] = canal × k + 0.5
 * truncado para uint16 (k = cobertura × alfa do traço).                     */

static inline float coverage_scalar(float nd2, float hardness)
{
    if (nd2 >= 1.0f) {
        return 0.0f;
    }
    if (hardness >= 0.999f) {
        return 1.0f;
    }
    float nd = sqrtf(nd2);
    if (nd <= hardness) {
        return 1.0f;
    }
    float c = 1.0f - (nd - hardness) / (1.0f - hardness);
    return c < 0.0f ? 0.0f : c;
}

void ya_span_scalar(float x, float y, float r2, float hardness, bool binary,
                    float alpha01, YaRGBA16 premul,
                    int32_t ix0, int32_t ix1, int32_t iy, uint16_t* out)
{
    const float dy = ((float)iy + 0.5f) - y;
    size_t i = 0;
    for (int32_t ix = ix0; ix <= ix1; ix++, i++) {
        const float dx = ((float)ix + 0.5f) - x;
        const float nd2 = (dx * dx + dy * dy) / r2;

        float c;
        if (binary) {
            c = nd2 < 1.0f ? 1.0f : 0.0f;
        } else {
            c = coverage_scalar(nd2, hardness);
        }
        const float k = c * alpha01;

        out[i * 4u + 0u] = (uint16_t)(k * (float)premul.r + 0.5f);
        out[i * 4u + 1u] = (uint16_t)(k * (float)premul.g + 0.5f);
        out[i * 4u + 2u] = (uint16_t)(k * (float)premul.b + 0.5f);
        out[i * 4u + 3u] = (uint16_t)(k * (float)premul.a + 0.5f);
    }
}

#ifdef __AVX2__
void ya_span_avx2(float x, float y, float r2, float hardness, bool binary,
                  float alpha01, YaRGBA16 premul,
                  int32_t ix0, int32_t ix1, int32_t iy, uint16_t* out)
{
    const float dy = ((float)iy + 0.5f) - y;

    const __m256 vdy = _mm256_set1_ps(dy);
    const __m256 vr2 = _mm256_set1_ps(r2);
    const __m256 vh = _mm256_set1_ps(hardness);
    const __m256 vhard = _mm256_set1_ps(0.999f);
    const __m256 vone = _mm256_set1_ps(1.0f);
    const __m256 vzero = _mm256_setzero_ps();
    const __m256 vhalf = _mm256_set1_ps(0.5f);
    const __m256 valpha = _mm256_set1_ps(alpha01);
    const __m256 vcr = _mm256_set1_ps((float)premul.r);
    const __m256 vcg = _mm256_set1_ps((float)premul.g);
    const __m256 vcb = _mm256_set1_ps((float)premul.b);
    const __m256 vca = _mm256_set1_ps((float)premul.a);

    int32_t ix = ix0;
    for (; ix + 8 <= ix1 + 1; ix += 8) {
        /* dx idêntico ao escalar: ((float)ix + 0.5f) - x, por pixel. */
        const __m256 vdx = _mm256_setr_ps(
            ((float)(ix + 0) + 0.5f) - x, ((float)(ix + 1) + 0.5f) - x,
            ((float)(ix + 2) + 0.5f) - x, ((float)(ix + 3) + 0.5f) - x,
            ((float)(ix + 4) + 0.5f) - x, ((float)(ix + 5) + 0.5f) - x,
            ((float)(ix + 6) + 0.5f) - x, ((float)(ix + 7) + 0.5f) - x);

        /* nd2 = (dx² + dy²) / r2 — mesma ordem do escalar (divisão, sem FMA). */
        const __m256 nd2 = _mm256_div_ps(
            _mm256_add_ps(_mm256_mul_ps(vdx, vdx), _mm256_mul_ps(vdy, vdy)), vr2);

        __m256 c;
        if (binary) {
            const __m256 lt = _mm256_cmp_ps(nd2, vone, _CMP_LT_OQ);
            c = _mm256_and_ps(lt, vone); /* 1.0f ou 0.0f */
        } else {
            /* Espelho exato de coverage_scalar(), sem early-return:
             * as máscaras aplicam as ramificações na mesma precedência. */
            const __m256 ge1 = _mm256_cmp_ps(nd2, vone, _CMP_GE_OQ);
            const __m256 hard = _mm256_cmp_ps(vh, vhard, _CMP_GE_OQ);
            const __m256 nd = _mm256_sqrt_ps(nd2);
            const __m256 le_h = _mm256_cmp_ps(nd, vh, _CMP_LE_OQ);
            const __m256 num = _mm256_sub_ps(nd, vh);
            const __m256 den = _mm256_sub_ps(vone, vh);
            __m256 falloff = _mm256_sub_ps(vone, _mm256_div_ps(num, den));
            falloff = _mm256_max_ps(falloff, vzero);
            c = _mm256_blendv_ps(falloff, vone, le_h);
            c = _mm256_blendv_ps(c, vone, hard);
            c = _mm256_blendv_ps(c, vzero, ge1);
        }

        const __m256 k = _mm256_mul_ps(c, valpha);
        const __m256 fr = _mm256_add_ps(_mm256_mul_ps(k, vcr), vhalf);
        const __m256 fg = _mm256_add_ps(_mm256_mul_ps(k, vcg), vhalf);
        const __m256 fb = _mm256_add_ps(_mm256_mul_ps(k, vcb), vhalf);
        const __m256 fa = _mm256_add_ps(_mm256_mul_ps(k, vca), vhalf);

        const __m256i ir = _mm256_cvttps_epi32(fr);
        const __m256i ig = _mm256_cvttps_epi32(fg);
        const __m256i ib = _mm256_cvttps_epi32(fb);
        const __m256i ia = _mm256_cvttps_epi32(fa);

        const __m128i r16 = _mm_packus_epi32(_mm256_castsi256_si128(ir),
                                              _mm256_extracti128_si256(ir, 1));
        const __m128i g16 = _mm_packus_epi32(_mm256_castsi256_si128(ig),
                                              _mm256_extracti128_si256(ig, 1));
        const __m128i b16 = _mm_packus_epi32(_mm256_castsi256_si128(ib),
                                              _mm256_extracti128_si256(ib, 1));
        const __m128i a16 = _mm_packus_epi32(_mm256_castsi256_si128(ia),
                                              _mm256_extracti128_si256(ia, 1));

        /* Interleaving RGBA por pixels: [rg] e [ba] em16 bits, depois
         * junção em unidades de 32 bits (r0g0|b0a0 → r0 g0 b0 a0). */
        const __m128i rg0 = _mm_unpacklo_epi16(r16, g16); /* px 0..3 */
        const __m128i rg1 = _mm_unpackhi_epi16(r16, g16); /* px 4..7 */
        const __m128i ba0 = _mm_unpacklo_epi16(b16, a16);
        const __m128i ba1 = _mm_unpackhi_epi16(b16, a16);

        _mm_storeu_si128((__m128i*)(out + (size_t)(ix - ix0 + 0) * 4u),
                         _mm_unpacklo_epi32(rg0, ba0)); /* px 0,1 */
        _mm_storeu_si128((__m128i*)(out + (size_t)(ix - ix0 + 2) * 4u),
                         _mm_unpackhi_epi32(rg0, ba0)); /* px 2,3 */
        _mm_storeu_si128((__m128i*)(out + (size_t)(ix - ix0 + 4) * 4u),
                         _mm_unpacklo_epi32(rg1, ba1)); /* px 4,5 */
        _mm_storeu_si128((__m128i*)(out + (size_t)(ix - ix0 + 6) * 4u),
                         _mm_unpackhi_epi32(rg1, ba1)); /* px 6,7 */
    }

    /* Cauda (0..7 px): usa o escalar — mesma rotina, mesma paridade. */
    if (ix <= ix1) {
        ya_span_scalar(x, y, r2, hardness, binary, alpha01, premul,
                       ix, ix1, iy, out + (size_t)(ix - ix0) * 4u);
    }
}
#endif /* __AVX2__ */

bool ya_span_simd_available(void)
{
#ifdef __AVX2__
    return true;
#else
    return false;
#endif
}
