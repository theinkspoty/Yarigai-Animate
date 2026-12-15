/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Matemática do traço (spec §3.2.B):
 *  1. Estabilização EMA + String Pull (lazy mouse)
 *  2. Spline Catmull-Rom CENTRÍPETA (α = 0.5 — sem auto-interseções)
 *  3. Amostragem por comprimento de arco → dabs em espaçamento constante
 *  Avaliação de pressão via LUTs (chamadas em brush_engine.c). */

#include "brush_internal.h"

#include <math.h>

static float dist2f(float ax, float ay, float bx, float by)
{
    float dx = bx - ax;
    float dy = by - ay;
    return sqrtf(dx * dx + dy * dy);
}

static float maxf_local(float a, float b)
{
    return a > b ? a : b;
}

/* -------------------------------------------------1. Estabilização ------- */
void ya_brush_stabilize(BrushEngine* e, const StrokePoint* raw, StrokePoint* out)
{
    *out = *raw;
    if (!e->has_prev) {
        return; /* primeiro ponto: sem histórico */
    }

    /* EMA ponderada (spec §3.2.B.1): filtra tremor mantendo resposta. */
    if (e->preset.ema_alpha > 0.0f && e->preset.ema_alpha < 1.0f) {
        float a = e->preset.ema_alpha;
        out->x = e->prev.x + (raw->x - e->prev.x) * a;
        out->y = e->prev.y + (raw->y - e->prev.y) * a;
    }

    /* String Pull / Lazy Mouse (spec §3.2.B.1): a ponta só se move quando a
     * corda virtual estica — permite curvas longas e precisas. */
    if (e->preset.string_radius > 0.0f) {
        float dx = out->x - e->string_x;
        float dy = out->y - e->string_y;
        float d = sqrtf(dx * dx + dy * dy);
        if (d > e->preset.string_radius) {
            float excess = (d - e->preset.string_radius) / d;
            e->string_x += dx * excess;
            e->string_y += dy * excess;
        }
        out->x = e->string_x;
        out->y = e->string_y;
    }
}

/* ---------------------------------- 2. Catmull-Rom centrípeta (α=0.5) ---- */
/* Componente escalar da avaliação por diferenças divididas (Bartels):
 * knots estritamente crescentes → sem divisão por zero mesmo com pontos
 * coincidentes (trechos degenerados da semente do traço). */

static float cr_component(float p0, float p1, float p2, float p3,
                          float t0, float t1, float t2, float t3, float t)
{
    float A1 = ((t1 - t) * p0 + (t - t0) * p1) / (t1 - t0);
    float A2 = ((t2 - t) * p1 + (t - t1) * p2) / (t2 - t1);
    float A3 = ((t3 - t) * p2 + (t - t2) * p3) / (t3 - t2);
    float B1 = ((t2 - t) * A1 + (t - t0) * A2) / (t2 - t0);
    float B2 = ((t3 - t) * A2 + (t - t1) * A3) / (t3 - t1);
    return ((t2 - t) * B1 + (t - t1) * B2) / (t2 - t1);
}

static void catmull_eval(const StrokePoint* p0, const StrokePoint* p1,
                         const StrokePoint* p2, const StrokePoint* p3,
                         float u, float* out_x, float* out_y)
{
    /* Parametrização centrípeta: Δt = ||pᵢ - pᵢ₋₁||^0.5 (α = 0.5). */
    float t0 = 0.0f;
    float t1 = t0 + maxf_local(sqrtf(dist2f(p0->x, p0->y, p1->x, p1->y)), 1e-3f);
    float t2 = t1 + maxf_local(sqrtf(dist2f(p1->x, p1->y, p2->x, p2->y)), 1e-3f);
    float t3 = t2 + maxf_local(sqrtf(dist2f(p2->x, p2->y, p3->x, p3->y)), 1e-3f);

    /* u ∈ [0,1] percorre o segmento p1→p2; o espaço de knots exige
     * t ∈ [t1,t2] — avaliar com u "cru" extrapola e diverge quando
     * t2−t1 é minúsculo (pontos coincidentes na semente/transição). */
    float t = t1 + (t2 - t1) * u;

    *out_x = cr_component(p0->x, p1->x, p2->x, p3->x, t0, t1, t2, t3, t);
    *out_y = cr_component(p0->y, p1->y, p2->y, p3->y, t0, t1, t2, t3, t);
}

/* ------------------------- 3. Amostragem por comprimento de arco --------- */
void ya_brush_draw_segment(BrushEngine* e)
{
    const StrokePoint* p0 = &e->cp[0];
    const StrokePoint* p1 = &e->cp[1];
    const StrokePoint* p2 = &e->cp[2];
    const StrokePoint* p3 = &e->cp[3];
    const float spacing = e->preset.spacing;

    float px = p1->x;
    float py = p1->y;
    float pp = p1->pressure;

    for (int s = 1; s <= YA_BRUSH_SUBDIV; s++) {
        float t = (float)s / (float)YA_BRUSH_SUBDIV;
        float qx, qy;
        catmull_eval(p0, p1, p2, p3, t, &qx, &qy);
        float qp = p1->pressure + (p2->pressure - p1->pressure) * t;

        float seg = dist2f(px, py, qx, qy);
        /* Emite dabs a cada `spacing` px ao longo do arco (elimina o efeito
         * de "colar de bolinhas" em traços velozes — spec §3.2.B.2). */
        while (e->accum + seg >= spacing) {
            float u = (spacing - e->accum) / seg;
            if (u < 0.0f) {
                u = 0.0f;
            } else if (u > 1.0f) {
                u = 1.0f;
            }
            float dx = px + (qx - px) * u;
            float dy = py + (qy - py) * u;
            float dp = pp + (qp - pp) * u;
            ya_brush_emit_dab(e, dx, dy, dp);
            px = dx;
            py = dy;
            pp = dp;
            seg = dist2f(px, py, qx, qy);
            e->accum = 0.0f;
        }
        e->accum += seg;
        px = qx;
        py = qy;
        pp = qp;
    }
}

/* ---------------------------------------------------- 4. Emissão --------- */
void ya_brush_emit_dab(BrushEngine* e, float x, float y, float pressure)
{
    float ps = ya_brush_lut_size(e, pressure);
    float pa = ya_brush_lut_alpha(e, pressure);

    float radius = e->preset.size * 0.5f * ps;
    if (radius < 0.25f) {
        radius = 0.25f;
    }
    float alpha = e->preset.opacity * e->preset.flow * pa;

    if (e->taper_active && e->taper_total > 0.0f) {
        /* Afine progressivo na cauda (spec §3.2.B.3). */
        float mult = e->taper_remaining / (e->taper_total + 1.0f);
        alpha *= mult;
        e->taper_remaining -= 1.0f;
    }

    if (alpha > 0.0f) {
        ya_dab_rasterize(&e->preset, e->premul_color, e->acquire,
                         e->user_ctx, x, y, radius, alpha);
    }
    e->dabs_emitted++;
}
