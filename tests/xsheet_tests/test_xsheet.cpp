/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Testes da X-Sheet vertical + Cel Bank (spec §3.3.A, §3.4.D, pilar 4):
 * - folha com colunas = tracks e linhas = frames (o tempo desce);
 * - mesmo desenho exposto em vários frames = UM banco de pixels (on twos);
 * - novo desenho por frame sem duplicação de memória;
 * - undo vale para o DESENHO (não para a tela), com playhead em outro frame. */

#include "model/document.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::printf("  FALHOU: %s (%s:%d)\n", (msg), __FILE__, __LINE__);  \
            ++g_failures;                                                      \
        }                                                                      \
    } while (0)

bool hasInk(const std::vector<std::uint8_t>& buf)
{
    for (std::size_t i = 0; i + 3 < buf.size(); i += 4) {
        if (buf[i] < 250 || buf[i + 1] < 250 || buf[i + 2] < 250) {
            return true;
        }
    }
    return false;
}

std::vector<std::uint8_t> composite(const model::Document& doc)
{
    std::vector<std::uint8_t> buf(
        static_cast<std::size_t>(doc.width()) * doc.height() * 4u);
    doc.compositeToRgba8(buf.data(), doc.width(), doc.height());
    return buf;
}

void drawStroke(model::Document& doc, float x0, float y0, float x1, float y1)
{
    doc.beginStroke(x0, y0, 1.0, 0.0);
    for (int i = 1; i <= 30; i++) {
        const float t = static_cast<float>(i) / 30.0f;
        doc.strokeTo(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, 1.0, i * 0.008);
    }
    doc.endStroke();
}

/* ------------------------------------------ Modelo vertical da folha ------ */
void test_vertical_sheet_model()
{
    std::printf("[xsheet] folha vertical: colunas = tracks, linhas = frames\n");

    model::Document doc(256, 256);
    model::XSheet& sheet = doc.xsheet();

    CHECK(sheet.trackCount() == 1, "folha comecou com 1 coluna (Cel A)");
    const std::uint64_t cel_a = doc.activeTrack();
    const std::uint64_t d1 = doc.assetAt(cel_a, 0);
    CHECK(d1 != 0, "frame 0 ja tem desenho exposto (padrao)");

    /* O índice do vetor de células É o número do frame (o tempo desce). */
    const model::XSheetTrack* track = sheet.trackAt(0);
    CHECK(track != nullptr && !track->cells.empty(), "coluna tem células");
    CHECK(track->cells[0].drawing_asset_id == d1,
          "cells[f] corresponde ao frame f");

    /* Expor além do fim estende a coluna (frames futuros). */
    sheet.expose(cel_a, 5, d1);
    CHECK(doc.frameCount() == 6, "coluna estendida até o frame 5");
    CHECK(doc.assetAt(cel_a, 5) == d1, "hold exposto no frame 5");
    CHECK(doc.assetAt(cel_a, 3) == 0, "frames intermediários vazios");

    /* Segunda coluna (ex: BG) é independente. */
    const std::uint64_t bg = doc.newTrack("BG_Sky");
    CHECK(sheet.trackCount() == 2, "segunda coluna criada");
    CHECK(doc.assetAt(bg, 0) == 0, "coluna nova começa vazia");
}

/* ------------------------ On twos: um desenho, muitos frames ------------- */
void test_single_drawing_many_frames()
{
    std::printf("[xsheet] on twos: mesmo desenho em 4 frames, 1 banco de pixels\n");

    model::Document doc(256, 256);
    const std::uint64_t track = doc.activeTrack();
    const std::uint64_t d1 = doc.assetAt(track, 0);
    CHECK(d1 != 0, "desenho inicial exposto");

    /* Expõe o MESMO desenho nos frames 0..3 (hold / exposure). */
    for (int f = 0; f <= 3; f++) {
        doc.expose(track, f, d1);
    }

    drawStroke(doc, 20.0f, 20.0f, 160.0f, 120.0f);
    CHECK(doc.assetCount() == 1, "1 desenho no Cel Bank (sem duplicacao)");

    for (int f = 0; f <= 3; f++) {
        doc.setFrame(f);
        CHECK(hasInk(composite(doc)), "tinta visível em todos os frames do hold");
        CHECK(doc.assetAt(track, f) == d1, "mesmo asset_id em todos");
    }

    /* Novo desenho no frame 4: só ele muda. */
    const std::uint64_t d2 = doc.newDrawing("2");
    doc.expose(track, 4, d2);
    doc.setFrame(4);
    CHECK(!hasInk(composite(doc)), "desenho novo começou em branco");

    drawStroke(doc, 40.0f, 40.0f, 90.0f, 90.0f);
    CHECK(doc.assetCount() == 2, "2 desenhos no Cel Bank");
    CHECK(hasInk(composite(doc)), "tinta do desenho 2 visível no frame 4");

    doc.setFrame(1);
    CHECK(hasInk(composite(doc)), "frame do hold intacto (desenho 1)");
}

/* --------------- Undo vale para o desenho, não para a tela --------------- */
void test_undo_restores_drawing_across_frames()
{
    std::printf("[xsheet] undo com playhead em outro frame restaura o desenho\n");

    model::Document doc(256, 256);
    const std::uint64_t track = doc.activeTrack();
    const std::uint64_t d1 = doc.assetAt(track, 0);
    for (int f = 0; f <= 3; f++) {
        doc.expose(track, f, d1); /* hold 0..3 */
    }

    drawStroke(doc, 20.0f, 20.0f, 160.0f, 120.0f);
    CHECK(hasInk(composite(doc)), "traço desenhado no frame 0");

    doc.setFrame(2); /* playhead em outro frame do mesmo desenho */
    CHECK(doc.undo(), "undo com playhead no frame 2");

    doc.setFrame(0);
    CHECK(!hasInk(composite(doc)), "frame 0 restaurado (branco)");
    doc.setFrame(2);
    CHECK(!hasInk(composite(doc)), "frame 2 (mesmo desenho) também restaurado");

    CHECK(doc.redo(), "redo disponível");
    doc.setFrame(0);
    CHECK(hasInk(composite(doc)), "redo restaurou o traço em todo o hold");
    doc.setFrame(3);
    CHECK(hasInk(composite(doc)), "hold inteiro de volta");
}

/* --------------- Traço em célula vazia cria e expõe desenho -------------- */
void test_stroke_in_empty_cell_auto_exposes()
{
    std::printf("[xsheet] traço em célula vazia cria e expõe desenho\n");

    model::Document doc(256, 256);
    doc.clearHistory();

    /* Tinta de referência no frame 0 (desenho 1): depois do traço no
     * frame 10, o desenho 1 precisa seguir intacto. */
    drawStroke(doc, 10.0f, 10.0f, 90.0f, 70.0f);
    CHECK(hasInk(composite(doc)), "traço de referencia no frame 0");

    doc.setFrame(10); /* frame sem exposição */

    const std::uint64_t before = doc.assetCount();
    drawStroke(doc, 30.0f, 30.0f, 120.0f, 80.0f);

    const std::uint64_t track = doc.activeTrack();
    const std::uint64_t exposed = doc.assetAt(track, 10);
    CHECK(exposed != 0, "célula vazia ganhou desenho exposto");
    CHECK(doc.assetCount() == before + 1, "exatamente 1 desenho novo");
    CHECK(doc.frameCount() >= 11, "folha estendida até o frame 10");
    CHECK(hasInk(composite(doc)), "tinta visível no frame 10");

    doc.setFrame(0);
    CHECK(hasInk(composite(doc)), "frame 0 (desenho 1) intacto");
}

/* -------- Edição estrutural da folha com undo (expor/marcar/limpar) ------ */
void test_structural_edits_undo()
{
    std::printf("[xsheet] edição estrutural: expor/marcar/limpar + undo/redo\n");

    model::Document doc(128, 128);
    doc.clearHistory();
    const std::uint64_t track = doc.activeTrack();
    /* Estado ANTES da primeira edição: o construtor já expôs o desenho
     * padrão no frame 0 — undo só pode voltar a estados que existiram. */
    const std::uint64_t initial = doc.assetAt(track, 0);
    CHECK(initial != 0, "frame 0 com desenho padrão antes das edições");

    const std::uint64_t a = doc.newDrawing("A");
    const std::uint64_t b = doc.newDrawing("B");
    CHECK(a != 0 && b != 0 && a != b, "2 desenhos no banco");

    CHECK(doc.exposeU(track, 0, a), "exposeU registra (frame 0)");
    CHECK(doc.assetAt(track, 0) == a, "A exposto no frame 0");
    CHECK(doc.exposeU(track, 5, b), "exposeU registra (frame 5)");
    CHECK(doc.assetAt(track, 5) == b, "B exposto no frame 5");
    CHECK(!doc.exposeU(track, 5, b), "mesma exposição não gera entrada");

    CHECK(doc.setMarkU(track, 0, model::CellMark::InBetween),
          "setMarkU muda a marca");
    CHECK(doc.xsheet().cellAt(track, 0)->mark == model::CellMark::InBetween,
          "marca ○ aplicada");

    CHECK(doc.clearCellU(track, 5), "clearCellU limpa");
    CHECK(doc.assetAt(track, 5) == 0, "frame 5 vazio");
    CHECK(!doc.clearCellU(track, 5), "célula vazia não gera entrada");

    CHECK(doc.renameAsset(b, "B2"), "renomear registra");
    CHECK(doc.findAsset(b)->label == "B2", "rótulo aplicado");

    /* Desfazer em LIFO: renomear → limpar → marcar → expor B → expor A. */
    CHECK(doc.undo() && doc.findAsset(b)->label == "B", "undo: rótulo");
    CHECK(doc.undo() && doc.assetAt(track, 5) == b, "undo: exposição de volta");
    CHECK(doc.undo() &&
              doc.xsheet().cellAt(track, 0)->mark == model::CellMark::Keyframe,
          "undo: marca ● restaurada");
    CHECK(doc.undo() && doc.assetAt(track, 5) == 0, "undo: expor B desfeito");
    CHECK(doc.undo() && doc.assetAt(track, 0) == initial,
          "undo: expor A desfeito (célula volta ao desenho padrão)");

    /* Redo re-aplica na mesma ordem. */
    CHECK(doc.redo() && doc.assetAt(track, 0) == a, "redo: expõe A");
    CHECK(doc.redo() && doc.assetAt(track, 5) == b, "redo: expõe B");
    CHECK(doc.redo() &&
              doc.xsheet().cellAt(track, 0)->mark == model::CellMark::InBetween,
          "redo: marca ○");
    CHECK(doc.redo() && doc.assetAt(track, 5) == 0, "redo: limpa frame 5");
    CHECK(doc.redo() && doc.findAsset(b)->label == "B2", "redo: renomeia");

    /* Pilha MISTA: traço de pixels por cima — undo desfaz pixels primeiro,
     * depois a estrutura. */
    doc.setFrame(0);
    drawStroke(doc, 10.0f, 10.0f, 90.0f, 70.0f);
    CHECK(hasInk(composite(doc)), "tinta no frame 0 (desenho A)");
    CHECK(doc.undo(), "undo do traço (entrada de pixels)");
    CHECK(!hasInk(composite(doc)), "pixels restaurados (A em branco)");
    CHECK(doc.undo(), "undo estrutural seguinte");
    CHECK(doc.findAsset(b)->label == "B", "renomear desfeito (pilha mista)");
}

} // namespace

int main()
{
    std::printf("Yarigai — testes da X-Sheet vertical (Estúdio Inkspoty)\n");

    test_vertical_sheet_model();
    test_single_drawing_many_frames();
    test_undo_restores_drawing_across_frames();
    test_stroke_in_empty_cell_auto_exposes();
    test_structural_edits_undo();

    if (g_failures != 0) {
        std::printf("\nFALHOU — %d verificacao(oes) com erro.\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf("\nOK — folha de exposição vertical íntegra.\n");
    return EXIT_SUCCESS;
}
