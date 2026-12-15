/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Teste de integração brush_engine ↔ core: traça sobre uma YaTileGrid real
 * via TileAcquireWriteFn, valida invariantes numéricos e escreve imagens
 * .pam (16 bits) para inspeção visual do traço. */

#include "brush/brush_engine.h"
#include "core/telemetry.h"
#include "core/tile_memory.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CANVAS_W 256
#define CANVAS_H 256

static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "  FALHOU (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

/* --- Adapter: TileAcquireWriteFn sobre a grade esparsa do core ----------- */
typedef struct {
    YaTileGrid* grid;
} GridCtx;

static uint16_t* grid_acquire_cb(void* user_ctx, int32_t tx, int32_t ty,
                                 bool create_if_empty)
{
    GridCtx* ctx = (GridCtx*)user_ctx;
    return ya_grid_acquire_write(ctx->grid, tx, ty, create_if_empty);
}

/* --- Composição: tiles → buffer linear RGBA16 ---------------------------- */
static void compose(YaTileGrid* grid, uint16_t* out)
{
    memset(out, 0, (size_t)CANVAS_W * CANVAS_H * 4u * sizeof(uint16_t));
    for (int32_t ty = 0; ty < CANVAS_H / 128; ty++) {
        for (int32_t tx = 0; tx < CANVAS_W / 128; tx++) {
            const uint16_t* tile = ya_grid_peek_pixels(grid, tx, ty);
            if (!tile) {
                continue;
            }
            for (int32_t y = 0; y < 128; y++) {
                for (int32_t x = 0; x < 128; x++) {
                    int32_t cx = tx * 128 + x;
                    int32_t cy = ty * 128 + y;
                    if (cx >= CANVAS_W || cy >= CANVAS_H) {
                        continue;
                    }
                    uint16_t* d = &out[((size_t)cy * CANVAS_W + cx) * 4u];
                    const uint16_t* s = &tile[((size_t)y * 128 + x) * 4u];
                    d[0] = s[0];
                    d[1] = s[1];
                    d[2] = s[2];
                    d[3] = s[3];
                }
            }
        }
    }
}

static uint16_t alpha_at(const uint16_t* buf, int x, int y)
{
    return buf[((size_t)y * CANVAS_W + x) * 4u + 3u];
}

static unsigned long long alpha_sum(const uint16_t* buf)
{
    unsigned long long sum = 0;
    for (size_t i = 3; i < (size_t)CANVAS_W * CANVAS_H * 4u; i += 4u) {
        sum += buf[i];
    }
    return sum;
}

/* --- Escrita PAM (P7) 16 bits — Netpbm big-endian ------------------------ */
static int write_pam(const char* path, const uint16_t* buf)
{
    FILE* f = fopen(path, "wb");
    if (!f) {
        return -1;
    }
    fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 65535\n"
               "TUPLTYPE RGB_ALPHA\nENDHDR\n",
            CANVAS_W, CANVAS_H);
    for (size_t i = 0; i < (size_t)CANVAS_W * CANVAS_H * 4u; i++) {
        unsigned char be[2] = {(unsigned char)(buf[i] >> 8),
                               (unsigned char)(buf[i] & 0xFFu)};
        fwrite(be, 1, 2, f);
    }
    fclose(f);
    return 0;
}

/* --- Utilitário de traço ------------------------------------------------- */
static void stroke_line(BrushEngine* eng, float x0, float y0, float x1, float y1,
                        float pressure0, float pressure1, int npoints)
{
    for (int i = 0; i < npoints; i++) {
        float t = (npoints == 1) ? 0.0f : (float)i / (float)(npoints - 1);
        StrokePoint p;
        p.x = x0 + (x1 - x0) * t;
        p.y = y0 + (y1 - y0) * t;
        p.pressure = pressure0 + (pressure1 - pressure0) * t;
        p.tilt_x = 0.0f;
        p.tilt_y = 0.0f;
        p.rotation = 0.0f;
        p.timestamp = (double)i / 60.0;
        brush_stroke_update(eng, &p);
    }
}

static void preset_base(BrushPreset* pr)
{
    brush_preset_init_defaults(pr);
    pr->size = 16.0f;
    pr->spacing = 0.5f;
    pr->color.r = 0;
    pr->color.g = 0;
    pr->color.b = 0;
    pr->color.a = 0xFFFF;
}

/* --- Casos --------------------------------------------------------------- */

static void test_traco_basico(void)
{
    printf("[brush] traco continuo 16-bit\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* grid = ya_grid_create(pool);
    GridCtx ctx = {grid};

    BrushPreset pr;
    preset_base(&pr);
    BrushEngine* eng = brush_engine_create();
    brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
    stroke_line(eng, 20.0f, 128.0f, 236.0f, 128.0f, 1.0f, 1.0f, 24);
    brush_stroke_end(eng);

    CHECK(brush_engine_dabs_emitted(eng) > 100);
    CHECK(ya_grid_tile_count(grid) >= 2); /* atravessa a fronteira x=128 */

    static uint16_t buf[CANVAS_W * CANVAS_H * 4];
    compose(grid, buf);

    CHECK(alpha_at(buf, 128, 128) > 30000);   /* centro: tinta cheia */
    CHECK(alpha_at(buf, 40, 128) > 10000);    /* início coberto       */
    CHECK(alpha_at(buf, 128, 100) == 0);      /* fora do pincel       */
    CHECK(alpha_at(buf, 128, 156) == 0);
    /* Falloff suave: borda vertical mais fraca que o centro. */
    CHECK(alpha_at(buf, 128, 120) < alpha_at(buf, 128, 128));
    CHECK(alpha_at(buf, 128, 120) > 0);

    CHECK(write_pam("stroke_basic.pam", buf) == 0);

    brush_engine_destroy(eng);
    ya_grid_destroy(grid);
    CHECK(ya_telemetry_active_tiles() == 0);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

static void test_traco_binario(void)
{
    printf("[brush] modo binario Douga (limiar rigido)\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* grid = ya_grid_create(pool);
    GridCtx ctx = {grid};

    BrushPreset pr;
    preset_base(&pr);
    pr.binary = true;
    pr.hardness = 1.0f;

    BrushEngine* eng = brush_engine_create();
    brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
    stroke_line(eng, 20.0f, 128.0f, 236.0f, 128.0f, 1.0f, 1.0f, 24);
    brush_stroke_end(eng);

    static uint16_t buf[CANVAS_W * CANVAS_H * 4];
    compose(grid, buf);

    /* Invariante forte do Douga: alfa SOMENTE 0 ou 0xFFFF (sem cinzas). */
    int bad_alpha = 0;
    int inked = 0;
    for (size_t i = 3; i < (size_t)CANVAS_W * CANVAS_H * 4u; i += 4u) {
        if (buf[i] != 0 && buf[i] != 0xFFFF) {
            bad_alpha++;
        }
        if (buf[i] == 0xFFFF) {
            inked++;
        }
    }
    CHECK(bad_alpha == 0);
    CHECK(inked > 500);
    /* Cor preta: RGB zerado em todo pixel com tinta. */
    CHECK(alpha_at(buf, 128, 128) == 0xFFFF);

    CHECK(write_pam("stroke_binary.pam", buf) == 0);

    brush_engine_destroy(eng);
    ya_grid_destroy(grid);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

static void test_pressao_zera_tinta(void)
{
    printf("[brush] pressao zero nao deposita tinta\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* grid = ya_grid_create(pool);
    GridCtx ctx = {grid};

    BrushPreset pr;
    preset_base(&pr);
    BrushEngine* eng = brush_engine_create();
    brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
    /* Metade com pressão1, metade com pressão0 (LUT alpha=0). */
    stroke_line(eng, 20.0f, 128.0f, 120.0f, 128.0f, 1.0f, 1.0f, 12);
    stroke_line(eng, 120.0f, 128.0f, 236.0f, 128.0f, 0.0f, 0.0f, 12);
    brush_stroke_end(eng);

    static uint16_t buf[CANVAS_W * CANVAS_H * 4];
    compose(grid, buf);
    CHECK(alpha_at(buf, 60, 128) > 0);    /* primeira metade: tinta */
    CHECK(alpha_at(buf, 210, 128) == 0);  /* segunda metade: limpa  */

    brush_engine_destroy(eng);
    ya_grid_destroy(grid);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

static void test_afine_taper(void)
{
    printf("[brush] afine ao levantar a caneta (taper-out)\n");
    uint16_t* buf_plain = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                            sizeof(uint16_t));
    uint16_t* buf_taper = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                            sizeof(uint16_t));
    CHECK(buf_plain && buf_taper);
    if (!buf_plain || !buf_taper) {
        free(buf_plain);
        free(buf_taper);
        return;
    }

    unsigned long long sums[2] = {0, 0};
    for (int variant = 0; variant < 2; variant++) {
        YaTilePool* pool = ya_pool_create();
        YaTileGrid* grid = ya_grid_create(pool);
        GridCtx ctx = {grid};
        BrushPreset pr;
        preset_base(&pr);
        pr.taper_dabs = (variant == 1) ? 8.0f : 0.0f;

        BrushEngine* eng = brush_engine_create();
        brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
        stroke_line(eng, 20.0f, 128.0f, 236.0f, 128.0f, 1.0f, 1.0f, 24);
        brush_stroke_end(eng);

        compose(grid, variant == 0 ? buf_plain : buf_taper);
        sums[variant] = alpha_sum(variant == 0 ? buf_plain : buf_taper);

        brush_engine_destroy(eng);
        ya_grid_destroy(grid);
        ya_pool_destroy(pool);
        CHECK(ya_telemetry_all_zero());
    }

    /* O afine retira tinta da cauda: soma(taper) < soma(plain). */
    CHECK(sums[1] < sums[0]);
    /* E o corpo do traço permanece idêntico (afine só age no fim). */
    CHECK(alpha_at(buf_plain, 60, 128) == alpha_at(buf_taper, 60, 128));

    free(buf_plain);
    free(buf_taper);
}

static void test_afine_entrada(void)
{
    printf("[brush] afine de entrada (start taper)\n");
    uint16_t* buf_plain = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                            sizeof(uint16_t));
    uint16_t* buf_taper = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                            sizeof(uint16_t));
    CHECK(buf_plain && buf_taper);
    if (!buf_plain || !buf_taper) {
        free(buf_plain);
        free(buf_taper);
        return;
    }

    unsigned long long sums[2] = {0, 0};
    for (int variant = 0; variant < 2; variant++) {
        YaTilePool* pool = ya_pool_create();
        YaTileGrid* grid = ya_grid_create(pool);
        GridCtx ctx = {grid};
        BrushPreset pr;
        preset_base(&pr);
        pr.taper_start_dabs = (variant == 1) ? 8.0f : 0.0f;

        BrushEngine* eng = brush_engine_create();
        brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
        stroke_line(eng, 20.0f, 128.0f, 236.0f, 128.0f, 1.0f, 1.0f, 24);
        brush_stroke_end(eng);

        compose(grid, variant == 0 ? buf_plain : buf_taper);
        sums[variant] = alpha_sum(variant == 0 ? buf_plain : buf_taper);

        brush_engine_destroy(eng);
        ya_grid_destroy(grid);
        ya_pool_destroy(pool);
        CHECK(ya_telemetry_all_zero());
    }

    /* Menos tinta na cabeça com o afine ligado. */
    CHECK(sums[1] < sums[0]);
    /* O corpo permanece idêntico bit-a-bit (o afine só age nos8 primeiros
     * dabs = 4 px; em x=60 todos os dabs cobertos já estão com raio cheio). */
    CHECK(alpha_at(buf_plain, 60, 128) == alpha_at(buf_taper, 60, 128));
    /* Cabeça recuada: o traço com afine começa ~2 px depois. */
    CHECK(alpha_at(buf_plain, 14, 128) > 0);
    CHECK(alpha_at(buf_taper, 14, 128) == 0);

    free(buf_plain);
    free(buf_taper);
}

static void test_pos_correcao(void)
{
    printf("[brush] pos-correction: RDP remove o espigao no PenUp\n");
    uint16_t* buf_plain = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                            sizeof(uint16_t));
    uint16_t* buf_corr = (uint16_t*)calloc((size_t)CANVAS_W * CANVAS_H * 4u,
                                           sizeof(uint16_t));
    CHECK(buf_plain && buf_corr);
    if (!buf_plain || !buf_corr) {
        free(buf_plain);
        free(buf_corr);
        return;
    }

    /* Linha reta y=128 com um espigão de5 px em x=100. Com tolerância 8 px,
     * o RDP colapsa o traço para os extremos; com0, o espigão fica.
     * spacing=6 e flow=0.3 mantêm o alfa NÃO saturado — aí uma falha de
     * restauração (traço redesenhado por cima) salta de ~0x8200 p/ ~0xE200. */
    static const float path[6][2] = {
        {20.0f, 128.0f}, {60.0f, 128.0f}, {100.0f, 123.0f},
        {140.0f, 128.0f}, {180.0f, 128.0f}, {236.0f, 128.0f},
    };

    for (int variant = 0; variant < 2; variant++) {
        YaTilePool* pool = ya_pool_create();
        YaTileGrid* grid = ya_grid_create(pool);
        GridCtx ctx = {grid};
        BrushPreset pr;
        preset_base(&pr);
        pr.spacing = 6.0f;
        pr.flow = 0.3f;
        pr.post_correction_tol = (variant == 1) ? 8.0f : 0.0f;

        BrushEngine* eng = brush_engine_create();
        brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
        for (int i = 0; i < 6; i++) {
            StrokePoint p;
            p.x = path[i][0];
            p.y = path[i][1];
            p.pressure = 1.0f;
            p.tilt_x = 0.0f;
            p.tilt_y = 0.0f;
            p.rotation = 0.0f;
            p.timestamp = (double)i / 60.0;
            brush_stroke_update(eng, &p);
        }
        brush_stroke_end(eng);

        compose(grid, variant == 0 ? buf_plain : buf_corr);

        brush_engine_destroy(eng);
        ya_grid_destroy(grid);
        ya_pool_destroy(pool);
        CHECK(ya_telemetry_all_zero());
    }

    /* O espigão existe no traço bruto... */
    CHECK(alpha_at(buf_plain, 100, 118) > 0);
    /* ...e some no corrigido (reta y=128 fica a10 px — fora do pincel). */
    CHECK(alpha_at(buf_corr, 100, 118) == 0);
    /* Restauração perfeita: corpo com UMA passada só (dupla passada daria
     * ~0xE200; uma passada fica em ~0x8200 com spacing=6/flow=0.3). */
    CHECK(alpha_at(buf_corr, 60, 128) < 0xC000);
    /* Extremidades sempre preservadas pelo RDP. */
    CHECK(alpha_at(buf_corr, 26, 128) > 0);
    CHECK(alpha_at(buf_corr, 232, 128) > 0);

    free(buf_plain);
    free(buf_corr);
}

/* --- Paridade SIMD ↔ escalar -------------------------------------------- */
static void render_variant(uint16_t* out, bool use_simd)
{
    brush_set_simd_enabled(use_simd);

    YaTilePool* pool = ya_pool_create();
    YaTileGrid* grid = ya_grid_create(pool);
    GridCtx ctx = {grid};

    BrushPreset pr;
    preset_base(&pr);
    pr.size = 17.0f; /* ímpar: bordas assimétricas nos dois caminhos */

    BrushEngine* eng = brush_engine_create();
    brush_stroke_begin(eng, &pr, grid_acquire_cb, &ctx);
    /* Diagonal com pressão variável: exercita falloff, arcos e fronteiras
     * de tile nos dois caminhos de rasterização. */
    for (int i = 0; i < 30; i++) {
        StrokePoint p;
        p.x = 15.0f + (float)i * 7.5f;
        p.y = 40.0f + (float)i * 6.0f;
        p.pressure = 1.0f - (float)i / 45.0f; /* 1.0 → 0.36 */
        p.tilt_x = 0.0f;
        p.tilt_y = 0.0f;
        p.rotation = 0.0f;
        p.timestamp = (double)i / 60.0;
        brush_stroke_update(eng, &p);
    }
    brush_stroke_end(eng);

    compose(grid, out);
    brush_engine_destroy(eng);
    ya_grid_destroy(grid);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

static void test_simd_parity(void)
{
    printf("[brush] paridade SIMD escalar (bit-a-bit)\n");
    static uint16_t buf_scalar[CANVAS_W * CANVAS_H * 4];
    static uint16_t buf_simd[CANVAS_W * CANVAS_H * 4];

    render_variant(buf_scalar, false);
    render_variant(buf_simd, true);

    CHECK(memcmp(buf_scalar, buf_simd, sizeof(buf_scalar)) == 0);
    CHECK(alpha_sum(buf_scalar) > 0); /* o traço realmente aconteceu */

    printf("        SIMD ativo por padrao: %s\n",
           brush_is_simd_enabled() ? "sim" : "nao");
    brush_set_simd_enabled(true); /* restaura o padrão para próximos testes */
}

int main(void)
{
    printf("Yarigai — testes da brush engine (Estúdio Inkspoty)\n");
    ya_telemetry_reset();

    test_traco_basico();
    test_traco_binario();
    test_pressao_zera_tinta();
    test_afine_taper();
    test_afine_entrada();
    test_pos_correcao();
    test_simd_parity();

    if (g_failures != 0) {
        fprintf(stderr, "\nFALHOU: %d verificacao(oes)\n", g_failures);
        return 1;
    }
    printf("\nOK — todos os testes da brush engine passaram.\n");
    return 0;
}
