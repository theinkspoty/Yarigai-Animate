/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Testes do UndoStack Copy-on-Write (spec §3.4 + §4.1) e da integração
 * no Document: undo/redo por troca de grade, compartilhamento de tiles
 * (refs) e orçamento de memória do histórico. */

#include "model/document.hpp"
#include "model/undo_stack.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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

/* ------------------------------------------------------- CoW do clone ----- */
void test_clone_shares_tiles_and_cow_on_write()
{
    std::printf("[undo] clone compartilha tiles; escrita faz CoW\n");

    YaTilePool* pool = ya_pool_create();
    YaTileGrid* live = ya_grid_create(pool);

    std::uint16_t* px =
        ya_grid_acquire_write(live, 0, 0, true);
    CHECK(px != nullptr, "aquisicao de escrita");
    px[0] = 1234u; /* marca o pixel (0,0) do canal R */

    YaTileGrid* snap = ya_grid_clone(live);
    CHECK(snap != nullptr, "clone nao nulo");
    CHECK(ya_grid_tile_count(snap) == 1, "clone tem 1 tile");

    CoreTile* t_live = ya_grid_peek(live, 0, 0);
    CoreTile* t_snap = ya_grid_peek(snap, 0, 0);
    CHECK(t_live == t_snap, "mesmo tile compartilhado (custo O(1))");
    CHECK(ya_tile_ref_count(t_live) == 2u, "ref_count == 2 apos snapshot");

    /* Escreve no vivo: CoW deve separar sem tocar no snapshot. */
    std::uint16_t* px2 = ya_grid_acquire_write(live, 0, 0, true);
    CHECK(px2 != nullptr, "re-aquisicao para escrita");
    CHECK(ya_grid_peek(live, 0, 0) != t_snap, "CoW clonou o tile");
    px2[0] = 999u;

    const std::uint16_t* snap_px = ya_grid_peek_pixels(snap, 0, 0);
    CHECK(snap_px != nullptr && snap_px[0] == 1234u,
          "snapshot preservou o valor original");

    ya_grid_destroy(snap);
    ya_grid_destroy(live);
    ya_pool_destroy(pool); /* sem vazamento: refs zeradas */
}

/* --------------------------------------------------- UndoStack puro ------- */
void test_undo_stack_swap_and_redo()
{
    std::printf("[undo] undo/redo por troca de grades (entradas com dono)\n");

    YaTilePool* pool = ya_pool_create();
    YaTileGrid* g0 = ya_grid_create(pool);
    model::UndoStack stack;

    stack.push(g0, 7);                  /* estado antes do traço, dono=7 */
    YaTileGrid* g1 = ya_grid_create(pool);
    ya_grid_acquire_write(g1, 0, 0, true); /* traço 1 desenhado */

    CHECK(stack.canUndo() && !stack.canRedo(), "pode desfazer, nao refazer");

    /* Simula o Document::undo: aplica a entrada ao dono e guarda o depois. */
    model::UndoEntry before = stack.popUndo();
    CHECK(before.owner == 7, "entrada carrega o dono (asset_id)");
    CHECK(before.grid != nullptr && before.grid != g1,
          "snapshot é grade própria (clone CoW)");
    CHECK(ya_grid_tile_count(before.grid) == ya_grid_tile_count(g0),
          "snapshot corresponde ao estado pre-traço");
    stack.pushRedoOwned(model::UndoEntry{g1, 7}); /* estado depois */
    CHECK(!stack.canUndo() && stack.canRedo(), "estado apos undo");

    /* Simula o Document::redo. */
    model::UndoEntry after = stack.popRedo();
    CHECK(after.grid == g1 && after.owner == 7, "redo devolve o estado do traço");
    stack.pushUndoOwned(model::UndoEntry{before.grid, 7});
    CHECK(stack.canUndo() && !stack.canRedo(), "estado apos redo");

    /* Novo push limpa o ramo de redo. */
    stack.push(after.grid, 7);
    CHECK(stack.canUndo() && !stack.canRedo(), "novo registro descarta redo");

    stack.clear();             /* destrói os snapshots (cópias) */
    ya_grid_destroy(g0);       /* estado original, sempre nosso */
    ya_grid_destroy(g1);       /* vivo — propriedade do teste */
    ya_pool_destroy(pool);
}

/* ------------------------------------------------------- Orçamento --------- */
void test_undo_budget_evicts_oldest()
{
    std::printf("[undo] orçamento do histórico (spec §4.1)\n");

    YaTilePool* pool = ya_pool_create();
    YaTileGrid* base = ya_grid_create(pool);
    ya_grid_acquire_write(base, 0, 0, true); /* 1 tile = 128 KiB lógicos */

    const std::size_t tile_bytes = YA_TILE_BYTES;
    model::UndoStack stack(2 * tile_bytes); /* teto: 2 snapshots */

    for (int i = 0; i < 5; i++) {
        stack.push(base, static_cast<std::uint64_t>(i + 1));
    }
    CHECK(stack.undoDepth() == 2, "profundidade limitada ao teto");
    CHECK(stack.evictedSnapshots() == 3, "3 snapshots mais antigos descartados");
    CHECK(stack.storedBytes() <= 2 * tile_bytes, "bytes dentro do orcamento");

    ya_grid_destroy(base);
    stack.clear();
    ya_pool_destroy(pool);
}

/* -------------------------------------------------- Integração Document ---- */
bool hasInk(const std::vector<std::uint8_t>& buf)
{
    for (std::size_t i = 0; i + 3 < buf.size(); i += 4) {
        if (buf[i] < 250 || buf[i + 1] < 250 || buf[i + 2] < 250) {
            return true;
        }
    }
    return false;
}

void test_document_undo_redo_roundtrip()
{
    std::printf("[undo] Document: desenhar, desfazer (branco), refazer (tinta)\n");

    model::Document doc(256, 256);
    const std::size_t bytes =
        static_cast<std::size_t>(doc.width()) * doc.height() * 4u;
    std::vector<std::uint8_t> buf(bytes);

    doc.compositeToRgba8(buf.data(), doc.width(), doc.height());
    CHECK(!hasInk(buf), "canvas comecou em branco");

    doc.beginStroke(20.0f, 20.0f, 1.0, 0.0);
    for (int i = 1; i <= 40; i++) {
        doc.strokeTo(20.0f + i * 3.0f, 20.0f + i * 2.0f, 1.0, i * 0.008);
    }
    doc.endStroke();
    doc.compositeToRgba8(buf.data(), doc.width(), doc.height());
    CHECK(hasInk(buf), "traço apareceu na composicao");
    CHECK(doc.canUndo() && !doc.canRedo(), "historico armazenou o traço");

    CHECK(doc.undo(), "undo devolveu true");
    doc.compositeToRgba8(buf.data(), doc.width(), doc.height());
    CHECK(!hasInk(buf), "undo limpou a tela (estado pre-traço)");
    CHECK(doc.canRedo(), "redo disponivel apos undo");

    CHECK(doc.redo(), "redo devolveu true");
    doc.compositeToRgba8(buf.data(), doc.width(), doc.height());
    CHECK(hasInk(buf), "redo restaurou o traço exatamente");

    /* Segundo traço após undo deve descartar o ramo de redo. */
    CHECK(doc.undo(), "undo de novo");
    doc.beginStroke(60.0f, 60.0f, 1.0, 1.0);
    doc.strokeTo(120.0f, 90.0f, 1.0, 1.01);
    doc.endStroke();
    CHECK(!doc.canRedo(), "novo traço descartou o ramo de redo");
    CHECK(doc.canUndo(), "undo disponivel para os dois traços");

    doc.clearHistory();
    CHECK(!doc.canUndo() && !doc.canRedo(), "historico limpo");
}

} // namespace

int main()
{
    std::printf("Yarigai — testes do UndoStack (Estúdio Inkspoty)\n");

    test_clone_shares_tiles_and_cow_on_write();
    test_undo_stack_swap_and_redo();
    test_undo_budget_evicts_oldest();
    test_document_undo_redo_roundtrip();

    if (g_failures != 0) {
        std::printf("\nFALHOU — %d verificacao(oes) com erro.\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf("\nOK — histórico Copy-on-Write íntegro.\n");
    return EXIT_SUCCESS;
}
