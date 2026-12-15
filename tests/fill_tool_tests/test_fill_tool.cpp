/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Testes do balde de tinta (spec §2 linha 209):
 * - preenche a região conectada limitada pelo contorno;
 * - Gap Closing: lacuna na linha não deixa a tinta escapar;
 * - tolerância de cor (faixas vizinhas);
 * - camada de referência: contorno em OUTRA grade, alvo intacto;
 * - contorno no próprio alvo: linha nunca é reescrita. */

#include "model/fill_tool.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" {
#include "core/tile_memory.h"
}

namespace {

int g_failures = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::printf("  FALHOU: %s (%s:%d)\n", (msg), __FILE__, __LINE__);  \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

constexpr int kW = 64;
constexpr int kH = 64;
constexpr int kTile = static_cast<int>(YA_TILE_SIZE);

/* Grade pertence ao pool (spec §3.1): um pool por teste, grades destruídas
 * antes do pool. */
struct Fixture {
    YaTilePool* pool;
    std::vector<YaTileGrid*> grids;

    Fixture()
        : pool(ya_pool_create())
    {
    }
    YaTileGrid* grid()
    {
        YaTileGrid* g = ya_grid_create(pool);
        if (!g) {
            std::abort();
        }
        grids.push_back(g);
        return g;
    }
    ~Fixture()
    {
        for (YaTileGrid* g : grids) {
            ya_grid_destroy(g);
        }
        ya_pool_destroy(pool);
    }
};

void setPx(YaTileGrid* g, int x, int y, std::uint16_t r, std::uint16_t ga,
           std::uint16_t b, std::uint16_t a)
{
    const std::int32_t tx = static_cast<std::int32_t>(x / kTile);
    const std::int32_t ty = static_cast<std::int32_t>(y / kTile);
    std::uint16_t* px = ya_grid_acquire_write(g, tx, ty, true);
    if (!px) {
        std::abort();
    }
    const int lx = x % kTile;
    const int ly = y % kTile;
    std::uint16_t* d = &px[(static_cast<std::size_t>(ly) * kTile + lx) * 4u];
    d[0] = r;
    d[1] = ga;
    d[2] = b;
    d[3] = a;
}

void getPx(const YaTileGrid* g, int x, int y, std::uint16_t out[4])
{
    const std::int32_t tx = static_cast<std::int32_t>(x / kTile);
    const std::int32_t ty = static_cast<std::int32_t>(y / kTile);
    const std::uint16_t* px = ya_grid_peek_pixels(g, tx, ty);
    if (!px) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    const int lx = x % kTile;
    const int ly = y % kTile;
    const std::uint16_t* s =
        &px[(static_cast<std::size_t>(ly) * kTile + lx) * 4u];
    out[0] = s[0];
    out[1] = s[1];
    out[2] = s[2];
    out[3] = s[3];
}

/* Quadrado 10..30 (lado 21) fechado, com lacuna opcional no topo (y=10,
 * x=21..24 → 4px) para testar o Gap Closing. */
void drawSquare(YaTileGrid* g, bool with_gap)
{
    for (int x = 10; x <= 30; x++) {
        if (with_gap && x >= 21 && x <= 24) {
            continue;
        }
        setPx(g, x, 10, 65535, 0, 0, 65535); /* topo      */
        setPx(g, x, 30, 65535, 0, 0, 65535); /* base      */
    }
    for (int y = 10; y <= 30; y++) {
        setPx(g, 10, y, 65535, 0, 0, 65535); /* esquerda  */
        setPx(g, 30, y, 65535, 0, 0, 65535); /* direita   */
    }
}

/* ------------------------------------------------------------ Preenchimento */
void test_fills_interior()
{
    std::printf("[fill] regiao conectada limitada pelo contorno\n");

    Fixture fx;
    YaTileGrid* target = fx.grid();
    YaTileGrid* ref = fx.grid();
    drawSquare(ref, false);

    model::FillOptions opts;
    opts.gap_radius = 0;
    opts.expand_under_line = false;
    const std::size_t n =
        model::FillTool::fill(target, ref, kW, kH, 20, 20, opts);

    CHECK(n == 19u * 19u, "interior 19x19 preenchido (361 px)");

    std::uint16_t px[4];
    getPx(target, 20, 20, px);
    CHECK(px[3] == 65535 && px[0] == 0, "miolo preto opaco");
    getPx(target, 5, 5, px);
    CHECK(px[3] == 0, "fora do quadrado intacto");

    /* Clique em cima da linha → nada. */
    CHECK(model::FillTool::fill(target, ref, kW, kH, 10, 10, opts) == 0,
          "semente na linha devolve 0");
}

/* ---------------------------------------------------------- Gap Closing --- */
void test_gap_closing()
{
    std::printf("[fill] Gap Closing: lacuna de 4px nao deixa escapar\n");

    /* Sem fechamento: a tinta escapa pela lacuna e alastra. */
    {
        Fixture fx;
        YaTileGrid* target = fx.grid();
        YaTileGrid* ref = fx.grid();
        drawSquare(ref, true);
        model::FillOptions opts;
        opts.gap_radius = 0;
        opts.expand_under_line = false;
        const std::size_t n =
            model::FillTool::fill(target, ref, kW, kH, 20, 20, opts);
        CHECK(n > 19u * 19u + 80u, "sem fechamento escapa (muito > interior)");
    }

    /* Com fechamento (raio 4 ≥ lacuna/2): fica contido no interior. */
    {
        Fixture fx;
        YaTileGrid* target = fx.grid();
        YaTileGrid* ref = fx.grid();
        drawSquare(ref, true);
        model::FillOptions opts;
        opts.gap_radius = 4;
        opts.expand_under_line = false;
        const std::size_t n =
            model::FillTool::fill(target, ref, kW, kH, 20, 20, opts);
        CHECK(n >= 19u * 19u && n <= 19u * 19u + 8u,
              "com fechamento contido no interior");
    }
}

/* ------------------------------------------------------------ Tolerância -- */
void test_tolerance()
{
    std::printf("[fill] tolerancia de cor separa faixas vizinhas\n");

    /* Sem parede: topo rgb=1000, base rgb=20000 (alfa 0 nos dois). */
    auto make = [](Fixture& fx) {
        YaTileGrid* g = fx.grid();
        for (int y = 0; y < kH; y++) {
            for (int x = 0; x < kW; x++) {
                setPx(g, x, y, y < kH / 2 ? 1000 : 20000, 0, 0, 0);
            }
        }
        return g;
    };

    model::FillOptions tight;
    tight.gap_radius = 0;
    tight.tolerance = 64;
    tight.expand_under_line = false;
    {
        Fixture fx;
        YaTileGrid* g = make(fx);
        const std::size_t n =
            model::FillTool::fill(g, nullptr, kW, kH, 5, 5, tight);
        CHECK(n == static_cast<std::size_t>(kW) * (kH / 2),
              "tolerancia apertada: só a faixa do topo");
    }
    {
        model::FillOptions loose = tight;
        loose.tolerance = 65535;
        Fixture fx;
        YaTileGrid* g = make(fx);
        const std::size_t n =
            model::FillTool::fill(g, nullptr, kW, kH, 5, 5, loose);
        CHECK(n == static_cast<std::size_t>(kW) * kH,
              "tolerancia larga: canvas inteiro");
    }
}

/* --------------------------------------- Camada de referência (outra grade) */
void test_reference_layer_expands_under_line()
{
    std::printf("[fill] camada de referencia: tinta +1px sob a linha\n");

    Fixture fx;
    YaTileGrid* target = fx.grid();
    YaTileGrid* ref = fx.grid();
    drawSquare(ref, false);

    model::FillOptions opts;
    opts.gap_radius = 4;
    opts.expand_under_line = true;
    const std::size_t n =
        model::FillTool::fill(target, ref, kW, kH, 20, 20, opts);

    /* Interior + os pixels de linha adjacentes (expansão sob o contorno). */
    CHECK(n > 19u * 19u && n < 19u * 19u + 100u,
          "interior + expansão sob a linha");

    /* A linha (na grade de referência) NÃO foi tocada. */
    std::uint16_t px[4];
    getPx(ref, 10, 20, px);
    CHECK(px[3] == 65535 && px[0] == 65535, "linha de referência intacta");

    /* No alvo, o pixel NA posição da linha recebeu tinta — é a expansão
     * +1px, que só acontece quando a linha vem de outra grade. */
    getPx(target, 10, 20, px);
    CHECK(px[3] == 65535 && px[0] == 0, "pixel sob a linha pintado");
}

/* ---------------------------------------- Contorno no próprio alvo --------- */
void test_target_line_art_never_overwritten()
{
    std::printf("[fill] contorno no alvo: linha vermelha nunca reescrita\n");

    Fixture fx;
    YaTileGrid* target = fx.grid();
    drawSquare(target, false); /* linha vermelha no PRÓPRIO alvo */

    model::FillOptions opts;
    opts.gap_radius = 4;
    opts.expand_under_line = true; /* deve ser ignorado (alvo == referência) */
    const std::size_t n =
        model::FillTool::fill(target, nullptr, kW, kH, 20, 20, opts);
    CHECK(n == 19u * 19u, "só o interior (sem expansão sobre o próprio traço)");

    std::uint16_t px[4];
    getPx(target, 10, 20, px);
    CHECK(px[0] == 65535 && px[1] == 0 && px[3] == 65535,
          "linha vermelha intacta");
    getPx(target, 20, 20, px);
    CHECK(px[0] == 0 && px[3] == 65535, "interior preto");
}

} // namespace

int main()
{
    std::printf("Yarigai — testes do balde de tinta (Estúdio Inkspoty)\n");

    test_fills_interior();
    test_gap_closing();
    test_tolerance();
    test_reference_layer_expands_under_line();
    test_target_line_art_never_overwritten();

    if (g_failures != 0) {
        std::printf("\nFALHOU — %d verificacao(oes) com erro.\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf("\nOK — balde de tinta íntegro.\n");
    return EXIT_SUCCESS;
}
