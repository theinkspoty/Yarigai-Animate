/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Interno da brush engine: estado do traço e contrato entre módulos.
 * NÃO incluir fora de brush_engine/src/. */

#ifndef YARIGAI_BRUSH_INTERNAL_H
#define YARIGAI_BRUSH_INTERNAL_H

#include "brush/brush_engine.h"
#include "core/tile_memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Resolução angular da spline por segmento (subdivisões). */
#define YA_BRUSH_SUBDIV 16

/* Pós-correction (spec §3.2.B.3 / anexo melhorias §1.3): limites de memória
 * dos scratchpads alocados POR TRAÇO em brush_stroke_begin (o hot path
 * brush_stroke_update continua sem nenhuma alocação — §1.1 pilar 5). */
#define YA_BRUSH_MAX_STROKE_POINTS 16384u
#define YA_BRUSH_MAX_PRE_TILES     512u
#define YA_BRUSH_TILE_BYTES \
    ((size_t)YA_TILE_SIZE * YA_TILE_SIZE * 4u * sizeof(uint16_t))

/* Pré-imagem de um tile tocado pelo traço (restauração no PenUp). */
struct YaPreTile {
    int32_t tx, ty;
    uint16_t* pixels; /* YA_BRUSH_TILE_BYTES (128 KB, malloc) */
};

struct BrushEngine {
    /* Preset copiado no begin (a engine não guarda ponteiro externo). */
    BrushPreset preset;
    YaRGBA16 premul_color;         /* cor premultiplicada1x por traço */
    TileAcquireWriteFn acquire;
    void* user_ctx;

    bool active;

    /* Estabilizadores (EMA + String Pull) */
    bool has_prev;
    StrokePoint prev;              /* último ponto estabilizado */
    float string_x, string_y;      /* ponta da corda (string pull) */

    /* Spline Catmull-Rom incremental:4 pontos de controle.
     * Segmento desenhado vai de cp[1] a cp[2]. */
    bool has_seed;
    StrokePoint cp[4];

    float accum;                   /* distância desde o último dab (px) */

    /* Afine ao levantar a caneta (taper-out, spec §3.2.B.3) */
    bool taper_active;
    float taper_remaining;
    float taper_total;

    /* Pós-correction (RDP + re-render, spec §3.2.B.3 / anexo §1.3).
     * pts == NULL significa recurso desligado (post_correction_tol == 0). */
    StrokePoint* pts;      /* pontos estabilizados do traço (scratchpad)   */
    uint8_t* keep;         /* marcas do RDP: 1 = ponto preservado          */
    uint32_t n_pts;        /* pontos armazenados                           */
    bool pc_overflow;      /* cap atingido → sem replay (degradação)       */
    struct YaPreTile pre_tiles[YA_BRUSH_MAX_PRE_TILES];
    uint32_t n_pre;        /* tiles com pré-imagem capturada               */

    /* LUTs de 256 entradas pressão → {escala de raio, multiplicador de alfa}
     * pré-calculadas no begin (spec §3.2.B.4). */
    float lut_size[256];
    float lut_alpha[256];

    uint64_t dabs_emitted;
};

/* --- stroke_math.c ------------------------------------------------------- */

/* Aplica EMA e/ou String Pull ao ponto bruto. */
void ya_brush_stabilize(BrushEngine* e, const StrokePoint* raw, StrokePoint* out);

/* Desenha o segmento cp[1] → cp[2] da spline, emitindo dabs. */
void ya_brush_draw_segment(BrushEngine* e);

/* Rasteriza um dab nas coordenadas do canvas. */
void ya_brush_emit_dab(BrushEngine* e, float x, float y, float pressure);

/* Ramer-Douglas-Peucker in-place: marca keep[] e compacta pts, devolvendo
 * a nova contagem (pontos preservados). Usado no PenUp (spec §3.2.B.3). */
uint32_t ya_brush_rdp_simplify(StrokePoint* pts, uint32_t n, float tol_px,
                               uint8_t* keep);

/* --- brush_engine.c ------------------------------------------------------ */

/* TileAcquireWriteFn de captura/restauração de pré-imagens: na primeira
 * toque de cada tile durante o traço, guarda uma cópia de128 KB antes de
 * qualquer escrita; no PenUp o replay parte dessas cópias. Encaminha para o
 * callback real quando a pós-correction está desligada. */
uint16_t* ya_brush_preimage_acquire(void* user_ctx, int32_t tile_x,
                                    int32_t tile_y, bool create_if_empty);

/* Libera pts/keep/pre-images (chamado no begin, no end e no destroy). */
void ya_brush_scrub(BrushEngine* e);

/* --- brush_engine.c (LUTs) ----------------------------------------------- */
float ya_brush_lut_size(const BrushEngine* e, float pressure);
float ya_brush_lut_alpha(const BrushEngine* e, float pressure);

/* --- pixel_blender.c ----------------------------------------------------- */

/* Compõe um dab circular (RGBA16 premultiplied "over") nos tiles obtidos
 * via callback. alpha01 ∈ [0,1] já inclui opacidade/flow/afine. */
void ya_dab_rasterize(const BrushPreset* preset,
                      YaRGBA16 premul_color,
                      TileAcquireWriteFn cb,
                      void* user_ctx,
                      float x,
                      float y,
                      float radius,
                      float alpha01);

#endif /* YARIGAI_BRUSH_INTERNAL_H */
