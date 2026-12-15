/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Camada 2: fronteira C pura da engine de brush proprietária (spec §3.2.A).
 *
 * A engine não conhece janelas, camadas nem arquivos: só recebe pontos de
 * caneta e escreve em tiles através do TileAcquireWriteFn (contrato C puro).
 *
 * Garantia de hot path (spec §1.1 pilar 5): durante brush_stroke_update
 * NENHUMA alocação dinâmica ocorre — todos os buffers são pré-allocados
 * em brush_engine_create(). */

#ifndef YARIGAI_BRUSH_BRUSH_ENGINE_H
#define YARIGAI_BRUSH_BRUSH_ENGINE_H

#include "core/types.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct BrushEngine BrushEngine;

/* Preset de pincel — struct de valores, inicializado com
 * brush_preset_init_defaults() e ajustado antes do traço. */
typedef struct BrushPreset {
    float size;          /* diâmetro máximo em pixels */
    float opacity;       /* 0.0f..1.0f */
    float flow;          /* 0.0f..1.0f por dab */
    float spacing;       /* distância entre dabs em pixels (ex: 0.5f) */
    float hardness;      /* 0.0f..1.0f — 1.0 = borda dura */
    YaRGBA16 color;      /* cor em 16 bits (straight alpha)               */
    bool binary;         /* modo Douga: limiar rígido sem anti-aliasing    */
    float ema_alpha;     /* estabilizador EMA: 0.0f = desligado           */
    float string_radius; /* estabilizador String Pull: 0.0f = desligado   */
    float taper_dabs;    /* dabs de afine ao levantar a caneta (0 = off)   */
    float taper_start_dabs;    /* dabs do afine de ENTRADA: o raio sobe de
                                * 0 a 1 em curva suave, ignorando a pressão
                                * ruidosa do toque inicial (0 = off)        */
    float post_correction_tol; /* px — Ramer-Douglas-Peucker no PenUp: o
                                * traço é re-renderizado a partir dos tiles
                                * pré-traço (0 = desligado; spec §3.2.B.3)  */
} BrushPreset;

/* Callback de acesso à memória (spec §3.2.A): devolve o ponteiro de escrita
 * RGBA16 premultiplied do tile (create_if_empty cria se necessário). */
typedef uint16_t* (*TileAcquireWriteFn)(void* user_ctx,
                                        int32_t tile_x,
                                        int32_t tile_y,
                                        bool create_if_empty);

void brush_preset_init_defaults(BrushPreset* preset);

BrushEngine* brush_engine_create(void);
void brush_engine_destroy(BrushEngine* engine);

void brush_stroke_begin(BrushEngine* engine,
                        const BrushPreset* preset,
                        TileAcquireWriteFn cb,
                        void* user_ctx);
void brush_stroke_update(BrushEngine* engine, const StrokePoint* point);
void brush_stroke_end(BrushEngine* engine);

/* Telemetria de dabs emitidos (testes/debug). */
uint64_t brush_engine_dabs_emitted(const BrushEngine* engine);

/* Kernels SIMD (testes/debug): desliga/liga o caminho AVX2 — o padrão é o
 * vetorial quando disponível; a saída dos dois caminhos é idêntica bit-a-bit
 * (garantido pelo teste brush.simd_parity). */
void brush_set_simd_enabled(bool enabled);
bool brush_is_simd_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* YARIGAI_BRUSH_BRUSH_ENGINE_H */
