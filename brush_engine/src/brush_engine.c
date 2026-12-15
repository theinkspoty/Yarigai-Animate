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
}

BrushEngine* brush_engine_create(void)
{
    return (BrushEngine*)calloc(1, sizeof(BrushEngine));
}

void brush_engine_destroy(BrushEngine* engine)
{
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
    memset(engine, 0, sizeof(*engine));
    engine->preset = *preset;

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

void brush_stroke_update(BrushEngine* engine, const StrokePoint* point)
{
    if (!engine || !engine->active || !point) {
        return;
    }
    StrokePoint stabilized;
    ya_brush_stabilize(engine, point, &stabilized);

    if (!engine->has_prev) {
        /* Primeiro ponto: semeia a spline com4 cópias (segmentos degenerados
         * no início — a curva só passa a desenhar no2º ponto novo). */
        engine->prev = stabilized;
        for (int i = 0; i < 4; i++) {
            engine->cp[i] = stabilized;
        }
        engine->string_x = stabilized.x;
        engine->string_y = stabilized.y;
        engine->has_prev = true;
        engine->has_seed = true;
        return;
    }

    /* Shift da janela de controle e desenho do segmento maduro. */
    engine->cp[0] = engine->cp[1];
    engine->cp[1] = engine->cp[2];
    engine->cp[2] = engine->cp[3];
    engine->cp[3] = stabilized;
    engine->prev = stabilized;
    ya_brush_draw_segment(engine);
}

void brush_stroke_end(BrushEngine* engine)
{
    if (!engine || !engine->active) {
        return;
    }

    /* Pós-correction parcial (spec §3.2.B.3): afine progressivo na cauda.
     * A correção de desvio por perda de contato fica para a iteração de
     * polish — o taper-out já elimina o "bico" do fim do traço. */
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
}

uint64_t brush_engine_dabs_emitted(const BrushEngine* engine)
{
    return engine ? engine->dabs_emitted : 0u;
}
