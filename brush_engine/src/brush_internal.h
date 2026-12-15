/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Interno da brush engine: estado do traço e contrato entre módulos.
 * NÃO incluir fora de brush_engine/src/. */

#ifndef YARIGAI_BRUSH_INTERNAL_H
#define YARIGAI_BRUSH_INTERNAL_H

#include "brush/brush_engine.h"

#include <stdbool.h>
#include <stdint.h>

/* Resolução angular da spline por segmento (subdivisões). */
#define YA_BRUSH_SUBDIV 16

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
