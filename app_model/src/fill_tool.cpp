/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Implementação do balde de tinta: snapshot denso → paredes → Gap Closing →
 * flood por pilha → expansão +1px → escrita por tile. */

#include "model/fill_tool.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace model {

namespace {

constexpr int kTile = static_cast<int>(YA_TILE_SIZE);
constexpr int kWallThreshold = 32768; /* linha binária: alfa > meio */
constexpr int kMaxGapRadius = 16;

/* Cópia densa da grade (0 = ausente/transparente). */
void snapshot(const YaTileGrid* grid, int w, int h,
              std::vector<std::uint16_t>& out)
{
    out.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u,
               0u);
    if (!grid) {
        return;
    }
    const int tiles_x = (w + kTile - 1) / kTile;
    const int tiles_y = (h + kTile - 1) / kTile;
    for (int ty = 0; ty < tiles_y; ty++) {
        for (int tx = 0; tx < tiles_x; tx++) {
            const std::uint16_t* tile =
                ya_grid_peek_pixels(grid, static_cast<std::int32_t>(tx),
                                    static_cast<std::int32_t>(ty));
            if (!tile) {
                continue;
            }
            for (int y = 0; y < kTile; y++) {
                const int cy = ty * kTile + y;
                if (cy >= h) {
                    break;
                }
                for (int x = 0; x < kTile; x++) {
                    const int cx = tx * kTile + x;
                    if (cx >= w) {
                        break;
                    }
                    const std::uint16_t* s =
                        &tile[(static_cast<std::size_t>(y) * kTile + x) * 4u];
                    std::uint16_t* d =
                        &out[(static_cast<std::size_t>(cy) * w + cx) * 4u];
                    d[0] = s[0];
                    d[1] = s[1];
                    d[2] = s[2];
                    d[3] = s[3];
                }
            }
        }
    }
}

void buildWalls(const std::vector<std::uint16_t>& px, int w, int h,
                std::vector<std::uint8_t>& walls)
{
    const std::size_t n = static_cast<std::size_t>(w) * h;
    walls.resize(n);
    for (std::size_t i = 0; i < n; i++) {
        walls[i] = px[i * 4u + 3u] > kWallThreshold ? 1u : 0u;
    }
}

/* Morfológico separável (dilata/erode horizontal + vertical). */
void dilateH(const std::vector<std::uint8_t>& s, std::vector<std::uint8_t>& d,
             int w, int h, int r)
{
    d = s;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            std::uint8_t m = 0;
            const int x0 = std::max(0, x - r);
            const int x1 = std::min(w - 1, x + r);
            for (int i = x0; i <= x1; i++) {
                m = std::max(m, s[static_cast<std::size_t>(y) * w + i]);
            }
            d[static_cast<std::size_t>(y) * w + x] = m;
        }
    }
}

void erodeH(const std::vector<std::uint8_t>& s, std::vector<std::uint8_t>& d,
            int w, int h, int r)
{
    d = s;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            std::uint8_t m = 255;
            const int x0 = std::max(0, x - r);
            const int x1 = std::min(w - 1, x + r);
            for (int i = x0; i <= x1; i++) {
                m = std::min(m, s[static_cast<std::size_t>(y) * w + i]);
            }
            d[static_cast<std::size_t>(y) * w + x] = m;
        }
    }
}

void dilateV(const std::vector<std::uint8_t>& s, std::vector<std::uint8_t>& d,
             int w, int h, int r)
{
    d = s;
    for (int y = 0; y < h; y++) {
        const int y0 = std::max(0, y - r);
        const int y1 = std::min(h - 1, y + r);
        for (int x = 0; x < w; x++) {
            std::uint8_t m = 0;
            for (int i = y0; i <= y1; i++) {
                m = std::max(m, s[static_cast<std::size_t>(i) * w + x]);
            }
            d[static_cast<std::size_t>(y) * w + x] = m;
        }
    }
}

void erodeV(const std::vector<std::uint8_t>& s, std::vector<std::uint8_t>& d,
            int w, int h, int r)
{
    d = s;
    for (int y = 0; y < h; y++) {
        const int y0 = std::max(0, y - r);
        const int y1 = std::min(h - 1, y + r);
        for (int x = 0; x < w; x++) {
            std::uint8_t m = 255;
            for (int i = y0; i <= y1; i++) {
                m = std::min(m, s[static_cast<std::size_t>(i) * w + x]);
            }
            d[static_cast<std::size_t>(y) * w + x] = m;
        }
    }
}

/* Fecho morfológico (dilata → erode) fecha lacunas de até 2·r na linha. */
void closeWalls(std::vector<std::uint8_t>& walls, int w, int h, int r)
{
    if (r <= 0) {
        return;
    }
    std::vector<std::uint8_t> a;
    std::vector<std::uint8_t> b;
    dilateH(walls, a, w, h, r);
    dilateV(a, b, w, h, r);
    erodeH(b, a, w, h, r);
    erodeV(a, walls, w, h, r);
}

int colorDist(const std::uint16_t* a, const std::uint16_t* b)
{
    int m = 0;
    for (int c = 0; c < 4; c++) {
        m = std::max(m, std::abs(static_cast<int>(a[c]) - static_cast<int>(b[c])));
    }
    return m;
}

} // namespace

std::size_t FillTool::fill(YaTileGrid* target, const YaTileGrid* reference,
                           int w, int h, int seed_x, int seed_y,
                           const FillOptions& opts)
{
    if (!target || w <= 0 || h <= 0 || seed_x < 0 || seed_y < 0 ||
        seed_x >= w || seed_y >= h) {
        return 0;
    }
    const int r = std::clamp(opts.gap_radius, 0, kMaxGapRadius);

    /* 1. Snapshot denso do alvo (e da referência, se houver). */
    std::vector<std::uint16_t> tgt;
    snapshot(target, w, h, tgt);

    std::vector<std::uint8_t> walls;
    if (reference && reference != target) {
        std::vector<std::uint16_t> ref;
        snapshot(reference, w, h, ref);
        buildWalls(ref, w, h, walls);
    } else {
        buildWalls(tgt, w, h, walls);
    }

    /* 2. Gap Closing sobre a máscara de contornos. */
    closeWalls(walls, w, h, r);

    const std::size_t seed = static_cast<std::size_t>(seed_y) * w + seed_x;
    if (walls[seed]) {
        return 0; /* clique em cima da linha: nada a pintar */
    }

    /* 3. Flood (pilha) pela cor da semente dentro da tolerância. */
    const std::uint16_t* seed_color = &tgt[seed * 4u];
    auto fillable = [&](std::size_t i) {
        return walls[i] == 0 && colorDist(&tgt[i * 4u], seed_color) <= opts.tolerance;
    };

    std::vector<std::uint8_t> region(static_cast<std::size_t>(w) * h, 0u);
    if (!fillable(seed)) {
        return 0;
    }
    std::vector<std::size_t> stack;
    stack.reserve(4096);
    region[seed] = 1u;
    stack.push_back(seed);
    while (!stack.empty()) {
        const std::size_t i = stack.back();
        stack.pop_back();
        const int x = static_cast<int>(i % static_cast<std::size_t>(w));
        const int y = static_cast<int>(i / static_cast<std::size_t>(w));
        const auto visit = [&](std::size_t j) {
            if (region[j] == 0 && fillable(j)) {
                region[j] = 1u;
                stack.push_back(j);
            }
        };
        if (x > 0) {
            visit(i - 1u);
        }
        if (x + 1 < w) {
            visit(i + 1u);
        }
        if (y > 0) {
            visit(i - static_cast<std::size_t>(w));
        }
        if (y + 1 < h) {
            visit(i + static_cast<std::size_t>(w));
        }
    }

    /* 4. Expansão +1px sob a linha (só se a linha é de OUTRA camada —
     * nunca reescreve o traço do próprio desenho alvo). */
    if (opts.expand_under_line && reference && reference != target) {
        std::vector<std::uint8_t> grow = region;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const std::size_t i =
                    static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
                if (region[i] != 0 || walls[i] == 0) {
                    continue;
                }
                const bool adj =
                    (x > 0 && region[i - 1u] != 0) ||
                    (x + 1 < w && region[i + 1u] != 0) ||
                    (y > 0 && region[i - static_cast<std::size_t>(w)] != 0) ||
                    (y + 1 < h && region[i + static_cast<std::size_t>(w)] != 0);
                if (adj) {
                    grow[i] = 1u;
                }
            }
        }
        region.swap(grow);
    }

    /* 5. Tinta premultiplied com opacidade. */
    std::uint16_t paint[4];
    for (int c = 0; c < 4; c++) {
        paint[c] = static_cast<std::uint16_t>(
            std::min(65535.0f, static_cast<float>(opts.color[c]) * opts.opacity));
    }

    /* 6. Escrita: uma aquisição de escrita por tile (CoW se compartilhado). */
    std::size_t filled = 0;
    const int tiles_x = (w + kTile - 1) / kTile;
    const int tiles_y = (h + kTile - 1) / kTile;
    for (int ty = 0; ty < tiles_y; ty++) {
        for (int tx = 0; tx < tiles_x; tx++) {
            std::uint16_t* px = nullptr;
            for (int y = 0; y < kTile; y++) {
                const int cy = ty * kTile + y;
                if (cy >= h) {
                    break;
                }
                for (int x = 0; x < kTile; x++) {
                    const int cx = tx * kTile + x;
                    if (cx >= w) {
                        break;
                    }
                    const std::size_t i = static_cast<std::size_t>(cy) * w + cx;
                    if (region[i] == 0) {
                        continue;
                    }
                    if (tgt[i * 4u] == paint[0] && tgt[i * 4u + 1u] == paint[1] &&
                        tgt[i * 4u + 2u] == paint[2] &&
                        tgt[i * 4u + 3u] == paint[3]) {
                        continue; /* já é a tinta */
                    }
                    if (!px) {
                        px = ya_grid_acquire_write(
                            target, static_cast<std::int32_t>(tx),
                            static_cast<std::int32_t>(ty), true);
                        if (!px) {
                            continue;
                        }
                    }
                    std::uint16_t* d =
                        &px[(static_cast<std::size_t>(y) * kTile + x) * 4u];
                    d[0] = paint[0];
                    d[1] = paint[1];
                    d[2] = paint[2];
                    d[3] = paint[3];
                    filled++;
                }
            }
        }
    }
    return filled;
}

} // namespace model
