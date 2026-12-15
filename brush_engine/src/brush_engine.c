/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Gerenciamento de contexto da brush engine: preset, LUTs e ciclo de vida
 * do traço. Zero alocação em brush_stroke_update (spec §1.1 pilar 5). */

#include "brush_internal.h"

#include <stdlib.h>
#include <string.h>

void brush_preset_init_defaults(BrushPreset* preset)
{
    if (!preset) {
        return;
    }
    memset(preset, 0, sizeof(*preset));
    preset->size = 8.0f;
    preset->opacity = 1.0f;
    preset->flow = 1.0f;
    preset->spacing = 0.5f;
    preset->hardness = 0.8f;
    preset->color.r = 0;
    preset->color.g = 0;
    preset->color.b = 0;
    preset->color.a = 0xFFFF;
    preset->binary = false;
    preset->ema_alpha = 0.0f;
    preset->string_radius = 0.0f;
    preset->taper_dabs = 0.0f;
    preset->taper_start_dabs = 0.0f;
    preset->post_correction_tol = 0.0f;
}

void ya_brush_scrub(BrushEngine* e)
{
    if (!e) {
        return;
    }
    free(e->pts);
    e->pts = NULL;
    free(e->keep);
    e->keep = NULL;
    for (uint32_t i = 0; i < e->n_pre; i++) {
        free(e->pre_tiles[i].pixels);
        e->pre_tiles[i].pixels = NULL;
    }
    e->n_pre = 0;
    e->n_pts = 0;
    e->pc_overflow = false;
}

BrushEngine* brush_engine_create(void)
{
    return (BrushEngine*)calloc(1, sizeof(BrushEngine));
}

void brush_engine_destroy(BrushEngine* engine)
{
    if (engine) {
        ya_brush_scrub(engine); /* traço abandonado sem stroke_end */
    }
    free(engine);
}

/* LUTs lineares pressão (0..255) → 0..1 (spec §3.2.B.4).
 * Curvas artísticas (taper de pressão, curva do genga) entram em iterações
 * posteriores sem mudar a API. */
static void build_luts(BrushEngine* e)
{
    for (int i = 0; i < 256; i++) {
        float p = (float)i / 255.0f;
        e->lut_size[i] = p;
        e->lut_alpha[i] = p;
    }
}

static float lut_lookup(const float* lut, float pressure)
{
    if (pressure <= 0.0f) {
        return lut[0];
    }
    if (pressure >= 1.0f) {
        return lut[255];
    }
    return lut[(int)(pressure * 255.0f)];
}

float ya_brush_lut_size(const BrushEngine* e, float pressure)
{
    return lut_lookup(e->lut_size, pressure);
}

float ya_brush_lut_alpha(const BrushEngine* e, float pressure)
{
    return lut_lookup(e->lut_alpha, pressure);
}

void brush_stroke_begin(BrushEngine* engine,
                        const BrushPreset* preset,
                        TileAcquireWriteFn cb,
                        void* user_ctx)
{
    if (!engine || !preset || !cb) {
        return;
    }
    ya_brush_scrub(engine); /* libera scratchpads de um traço anterior */
    memset(engine, 0, sizeof(*engine));
    engine->preset = *preset;

    /* Scratchpads da pós-correction: alocados AQUI (por traço), nunca no
     * hot path brush_stroke_update (§1.1 pilar 5). Se a alocação falhar,
     * a pós-correction simplesmente desliga para este traço. */
    if (preset->post_correction_tol > 0.0f) {
        engine->pts = (StrokePoint*)malloc(
            YA_BRUSH_MAX_STROKE_POINTS * sizeof(StrokePoint));
        engine->keep =
            (uint8_t*)malloc(YA_BRUSH_MAX_STROKE_POINTS * sizeof(uint8_t));
        if (!engine->pts || !engine->keep) {
            free(engine->pts);
            engine->pts = NULL;
            free(engine->keep);
            engine->keep = NULL;
        }
    }

    /* Limites defensivos (spec §3.2) */
    if (engine->preset.size < 1.0f) {
        engine->preset.size = 1.0f;
    }
    if (engine->preset.spacing < 0.1f) {
        engine->preset.spacing = 0.1f;
    }

    /* Cor premultiplicada uma única vez por traço. */
    engine->premul_color.r = preset->color.r;
    engine->premul_color.g = preset->color.g;
    engine->premul_color.b = preset->color.b;
    engine->premul_color.a = preset->color.a;
    if (preset->color.a != 0xFFFF) {
        uint32_t a = preset->color.a;
        engine->premul_color.r = (uint16_t)(((uint32_t)preset->color.r * a) / 0xFFFFu);
        engine->premul_color.g = (uint16_t)(((uint32_t)preset->color.g * a) / 0xFFFFu);
        engine->premul_color.b = (uint16_t)(((uint32_t)preset->color.b * a) / 0xFFFFu);
    }

    engine->acquire = cb;
    engine->user_ctx = user_ctx;
    engine->active = true;
    engine->has_prev = false;
    engine->has_seed = false;
    engine->accum = 0.0f;
    engine->taper_active = false;
    engine->dabs_emitted = 0;
    build_luts(engine);
}

/* Primeira toque de cada tile durante o traço: guarda a pré-imagem (128 KB)
 * ANTES de qualquer escrita — é a partir dela que o replay do PenUp
 * re-renderiza. Com a pós-correction desligada, apenas encaminha. */
uint16_t* ya_brush_preimage_acquire(void* user_ctx, int32_t tile_x,
                                    int32_t tile_y, bool create_if_empty)
{
    BrushEngine* e = (BrushEngine*)user_ctx;
    uint16_t* tile = e->acquire(e->user_ctx, tile_x, tile_y, create_if_empty);
    if (!tile || !e->pts || e->pc_overflow) {
        return tile;
    }
    for (uint32_t i = 0; i < e->n_pre; i++) {
        if (e->pre_tiles[i].tx == tile_x && e->pre_tiles[i].ty == tile_y) {
            return tile; /* já capturado */
        }
    }
    if (e->n_pre >= YA_BRUSH_MAX_PRE_TILES) {
        e->pc_overflow = true; /* sem pré-imagem completa → sem replay */
        return tile;
    }
    uint16_t* copy = (uint16_t*)malloc(YA_BRUSH_TILE_BYTES);
    if (!copy) {
        e->pc_overflow = true;
        return tile;
    }
    memcpy(copy, tile, YA_BRUSH_TILE_BYTES);
    e->pre_tiles[e->n_pre].tx = tile_x;
    e->pre_tiles[e->n_pre].ty = tile_y;
    e->pre_tiles[e->n_pre].pixels = copy;
    e->n_pre++;
    return tile;
}

/* Empurra um ponto JÁ estabilizado para a spline (compartilhado entre o
 * traço ao vivo e o replay do PenUp — sem dupla filtragem no replay). */
static void ya_brush_feed_point(BrushEngine* e, const StrokePoint* stabilized)
{
    if (!e->has_prev) {
        /* Primeiro ponto: semeia a spline com4 cópias (segmentos degenerados
         * no início — a curva só passa a desenhar no2º ponto novo). */
        e->prev = *stabilized;
        for (int i = 0; i < 4; i++) {
            e->cp[i] = *stabilized;
        }
        e->string_x = stabilized->x;
        e->string_y = stabilized->y;
        e->has_prev = true;
        e->has_seed = true;
        return;
    }

    /* Shift da janela de controle e desenho do segmento maduro. */
    e->cp[0] = e->cp[1];
    e->cp[1] = e->cp[2];
    e->cp[2] = e->cp[3];
    e->cp[3] = *stabilized;
    e->prev = *stabilized;
    ya_brush_draw_segment(e);
}

void brush_stroke_update(BrushEngine* engine, const StrokePoint* point)
{
    if (!engine || !engine->active || !point) {
        return;
    }
    StrokePoint stabilized;
    ya_brush_stabilize(engine, point, &stabilized);

    /* Pós-correction: registra o ponto já estabilizado — o RDP do PenUp
     * re-renderiza o traço a partir destes pontos (nunca aloca aqui:
     * o buffer veio do brush_stroke_begin, §1.1 pilar 5). */
    if (engine->pts && !engine->pc_overflow) {
        if (engine->n_pts < YA_BRUSH_MAX_STROKE_POINTS) {
            engine->pts[engine->n_pts++] = stabilized;
        } else {
            engine->pc_overflow = true;
        }
    }

    ya_brush_feed_point(engine, &stabilized);
}

void brush_stroke_end(BrushEngine* engine)
{
    if (!engine || !engine->active) {
        return;
    }

    /* Pós-correction completa (spec §3.2.B.3 / anexo melhorias §1.3): no
     * PenUp, Ramer-Douglas-Peucker remove micro-ondulações (tolerância em
     * px) e o traço é re-renderizado a partir das pré-imagens dos tiles —
     * o traço bruto some e a versão simplificada ocupa o lugar. Se algum
     * tile escapou da captura (cap/malloc), o traço ao vivo permanece. */
    if (engine->pts && engine->keep && !engine->pc_overflow &&
        engine->n_pre > 0u && engine->n_pts >= 2u) {
        const uint32_t before = engine->n_pts;
        const uint32_t after = ya_brush_rdp_simplify(
            engine->pts, before, engine->preset.post_correction_tol,
            engine->keep);
        if (after >= 2u && after < before) {
            /* 1. Devolve cada tile capturado ao estado pré-traço. */
            for (uint32_t i = 0; i < engine->n_pre; i++) {
                uint16_t* tile = ya_brush_preimage_acquire(
                    engine, engine->pre_tiles[i].tx,
                    engine->pre_tiles[i].ty, false);
                if (tile) {
                    memcpy(tile, engine->pre_tiles[i].pixels,
                           YA_BRUSH_TILE_BYTES);
                }
            }

            /* 2. Zera o estado de desenho e re-renderiza a curva simples
             *    (os pontos já estão estabilizados — o replay não passa
             *    de novo por EMA/String Pull). */
            engine->accum = 0.0f;
            engine->has_prev = false;
            engine->has_seed = false;
            engine->taper_active = false;
            engine->dabs_emitted = 0;
            for (uint32_t i = 0; i < after; i++) {
                ya_brush_feed_point(engine, &engine->pts[i]);
            }
        }
    }

    /* Cauda: último segmento + taper-out (comum aos dois caminhos). */
    if (engine->preset.taper_dabs >= 1.0f && engine->has_seed) {
        engine->taper_active = true;
        engine->taper_total = engine->preset.taper_dabs;
        engine->taper_remaining = engine->preset.taper_dabs;

        /* Último segmento: p2 = último ponto, p3 duplicado (fecha a curva). */
        engine->cp[0] = engine->cp[1];
        engine->cp[1] = engine->cp[2];
        engine->cp[2] = engine->cp[3];
        engine->cp[3] = engine->cp[2];
        ya_brush_draw_segment(engine);
        engine->taper_active = false;
    } else if (engine->has_seed) {
        /* Sem afine: ainda desenha o segmento pendente até o último ponto. */
        engine->cp[0] = engine->cp[1];
        engine->cp[1] = engine->cp[2];
        engine->cp[2] = engine->cp[3];
        engine->cp[3] = engine->cp[2];
        ya_brush_draw_segment(engine);
    }

    engine->active = false;
    engine->has_prev = false;
    engine->has_seed = false;
    ya_brush_scrub(engine); /* solta pts/keep/pre-images */
}

uint64_t brush_engine_dabs_emitted(const BrushEngine* engine)
{
    return engine ? engine->dabs_emitted : 0u;
}
