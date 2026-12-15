/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Testes da Light Table / Onion Skin (spec §3.3.B):
 * - modo RELATIVO AO CEL: holds não consomem a janela (padrão japonês);
 * - modo ABSOLUTO por frame: exatamente F−1..F−N e F+1..F+N;
 * - decaimento de opacidade near → far;
 * - composição tingida: passado magenta, futuro ciano, atual preto. */

#include "model/document.hpp"
#include "model/light_table.hpp"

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

/* Folha de teste: desenho 1 nos frames 0-2, desenho 2 nos 3-4, desenho 3
 * nos 5-6 (todos "on twos/threes" com holds). */
model::XSheet makeSheet()
{
    model::XSheet sheet;
    const std::uint64_t t = sheet.newTrack("Cel A");
    for (int f = 0; f <= 2; f++) {
        sheet.expose(t, f, 1);
    }
    for (int f = 3; f <= 4; f++) {
        sheet.expose(t, f, 2);
    }
    for (int f = 5; f <= 6; f++) {
        sheet.expose(t, f, 3);
    }
    return sheet;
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

struct Rgb {
    int r, g, b;
};

Rgb pixelAt(const std::vector<std::uint8_t>& buf, int w, int x, int y)
{
    const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
    return Rgb{buf[i], buf[i + 1], buf[i + 2]};
}

/* ------------------------------------- Relativo ao cel (padrão japonês) --- */
void test_relative_skips_holds()
{
    std::printf("[light] relativo: holds não consomem a janela\n");

    model::XSheet sheet = makeSheet();
    model::LightTable lt;
    lt.settings.enabled = true;
    lt.settings.relative_to_cel = true;
    lt.settings.depth = 2;

    /* Frame 6 (desenho 3 corrente): trás tem hold do 3 (5), hold do 2
     * (4-3) e hold do 1 (2-0) — a janela deve encontrar 2 e 1. */
    const std::uint64_t track = sheet.trackAt(0)->track_id;
    const auto onion = lt.resolve(sheet, track, 6, 3);

    CHECK(onion.size() == 2, "2 desenhos distintos projetados");
    CHECK(onion[0].asset_id == 2 && onion[0].distance == 1 && onion[0].past,
          "mais próximo = desenho 2 (passado)");
    CHECK(onion[1].asset_id == 1 && onion[1].distance == 2 && onion[1].past,
          "segundo = desenho 1, apesar do hold de 3 quadros");

    /* Desligada → nada. */
    lt.settings.enabled = false;
    CHECK(lt.resolve(sheet, track, 6, 3).empty(), "desligada não projeta");
}

/* ------------------------------------------------- Absoluto por frame ----- */
void test_absolute_by_frame()
{
    std::printf("[light] absoluto: exatamente F−1..F−N e F+1..F+N\n");

    model::XSheet sheet = makeSheet();
    const std::uint64_t track = sheet.trackAt(0)->track_id;
    model::LightTable lt;
    lt.settings.enabled = true;
    lt.settings.relative_to_cel = false;
    lt.settings.depth = 2;

    /* Frame 4 (desenho 2): F−1=3 é hold do próprio 2 (ignorado — igual à
     * folha atual), F−2=2 é desenho 1; F+1=5 é desenho 3, F+2=6 hold. */
    const auto onion = lt.resolve(sheet, track, 4, 2);
    CHECK(onion.size() == 2, "2 projeções (F−2 e F+1)");
    bool has_prev = false;
    bool has_next = false;
    for (const model::OnionFrame& o : onion) {
        if (o.past && o.asset_id == 1 && o.distance == 2) {
            has_prev = true;
        }
        if (!o.past && o.asset_id == 3 && o.distance == 1) {
            has_next = true;
        }
    }
    CHECK(has_prev, "passado = F−2 (desenho 1) com distância 2");
    CHECK(has_next, "futuro = F+1 (desenho 3) com distância 1");
}

/* ------------------------------------------------------ Decaimento -------- */
void test_opacity_decay()
{
    std::printf("[light] decaimento de opacidade near → far\n");

    model::LightTable lt;
    lt.settings.depth = 2;
    lt.settings.near_opacity = 0.45f;
    lt.settings.far_opacity = 0.15f;

    CHECK(lt.opacityFor(1) > 0.44f && lt.opacityFor(1) < 0.46f, "dist 1 = 0.45");
    CHECK(lt.opacityFor(2) > 0.14f && lt.opacityFor(2) < 0.16f, "dist 2 = 0.15");
    CHECK(lt.opacityFor(9) < 0.16f, "além do depth usa o piso (far)");
    CHECK(lt.opacityFor(0) == 0.0f, "distância 0 não projeta");
}

/* ------------------------------------- Composição tingida no documento ----- */
void test_tinted_composition()
{
    std::printf("[light] composição: passado magenta, futuro ciano, atual preto\n");

    model::Document doc(256, 256);
    const std::uint64_t track = doc.activeTrack();

    /* 3 desenhos em 3 frames: 0 (passado), 1 (atual), 2 (futuro). */
    doc.expose(track, 0, doc.assetAt(track, 0));
    const std::uint64_t d2 = doc.newDrawing("2");
    doc.expose(track, 1, d2);
    const std::uint64_t d3 = doc.newDrawing("3");
    doc.expose(track, 2, d3);

    doc.setFrame(0);
    drawStroke(doc, 10.0f, 10.0f, 80.0f, 60.0f);   /* A: passado  */
    doc.setFrame(1);
    drawStroke(doc, 90.0f, 10.0f, 160.0f, 60.0f);  /* B: atual   */
    doc.setFrame(2);
    drawStroke(doc, 170.0f, 10.0f, 240.0f, 60.0f); /* C: futuro  */

    doc.setFrame(1);
    doc.lightTable().settings.enabled = true;
    doc.lightTable().settings.relative_to_cel = true;
    doc.lightTable().settings.depth = 1;

    std::vector<std::uint8_t> buf(256u * 256u * 4u);
    doc.compositeToRgba8(buf.data(), 256, 256);

    /* Pontos no miolo de cada traço (pontos médios das linhas). */
    const Rgb past = pixelAt(buf, 256, 45, 35);
    const Rgb cur = pixelAt(buf, 256, 125, 35);
    const Rgb fut = pixelAt(buf, 256, 205, 35);

    CHECK(past.r > past.g + 30, "passado tingido de magenta/vermelho");
    CHECK(fut.b > fut.r + 30, "futuro tingido de azul/ciano");
    CHECK(cur.r < 80 && cur.g < 80 && cur.b < 80, "desenho atual preto puro");

    /* Sem Light Table, a referência some. */
    doc.lightTable().settings.enabled = false;
    doc.compositeToRgba8(buf.data(), 256, 256);
    const Rgb off = pixelAt(buf, 256, 45, 35);
    CHECK(off.r > 250 && off.g > 250 && off.b > 250,
          "desligada: região do passado em branco");
}

} // namespace

int main()
{
    std::printf("Yarigai — testes da Light Table (Estúdio Inkspoty)\n");

    test_relative_skips_holds();
    test_absolute_by_frame();
    test_opacity_decay();
    test_tinted_composition();

    if (g_failures != 0) {
        std::printf("\nFALHOU — %d verificacao(oes) com erro.\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf("\nOK — mesa de luz íntegra.\n");
    return EXIT_SUCCESS;
}
