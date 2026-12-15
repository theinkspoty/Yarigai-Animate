# Yarigai — by Inkspoty

**Yarigai** é um software proprietário de ilustração e animação 2D tradicional
no fluxo de estúdio japonês (*Sakuga*, *Genga*, *Douga*, *Shiage*, *Satsuei*).

> **Desenvolvido pelo Estúdio Inkspoty.**
> © Inkspoty. Todos os direitos reservados.

Propriedade exclusiva do **Estúdio Inkspoty** — nenhum build pode remover a
identificação do estúdio (título da janela, diálogo Sobre, cabeçalhos de código,
exports `.jsx` e metadados de arquivo).

## Stack

- **C11** — `core/` (tiles, memória, serialização) e `brush_engine/` (motor proprietário, SIMD AVX2/NEON)
- **C++20** — `app_model/` (documento, X-Sheet, câmera 2.5D, exportação) e `ui_qt6/` (Qt 6 + QRhi)
- **FFmpeg** — áudio e encoding de vídeo; **LZ4/Zstd/XXH3** — compressão/deduplicação
- **Rust** — apenas complemento pontual via FFI C (ver §1.3 da especificação)

## Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DYARIGAI_ENABLE_SANITIZERS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure   # 6 suítes
./build/ui_qt6/yarigai                       # executa a janela
```

Requisitos: CMake ≥ 3.20, Ninja, Qt 6 (Widgets), GCC/Clang com sanitizers
(ASan/UBSan).

## Status (15/12/2026)

| Fase | Entrega | Estado |
|---|---|---|
| 1 | `core/` — TilePool, arenas, CoW, grade esparsa, telemetria | ✅ |
| 1 | `brush_engine/` — estabilizador, Catmull-Rom, blend RGBA16, modo Douga binário, AVX2 bit a bit | ✅ |
| 2a | Viewport por software (`QImage`) + executável `yarigai` | ✅ |
| 2 | `UndoStack` CoW orçamentado (§4.1, 512 MiB) com entradas por dono | ✅ |
| 3a | `CelBank` + **X-Sheet vertical** (§3.4.D) + `XSheetWidget` no dock | ✅ |
| 3b | **Light Table** — onion skin relativo ao cel / absoluto, tingido magenta-ciano | ✅ |
| 3c | **Fill Tool** — flood fill + Gap Closing + camada de referência | ✅ |
| 3d | **Edição na X-Sheet** — menu de contexto, ●/○, renomear, undo estrutural | ✅ |
| 2b | Viewport QRhi (Vulkan) com upload parcial de tiles | ⬜ |
| 4 | Áudio, exportação FFmpeg, swap LZ4, sub-camadas | ⬜ |

Testes: `core.tile_memory`, `brush.stroke`, `model.undo_stack`,
`model.xsheet`, `model.light_table`, `model.fill_tool` — todos passando
com ASan/UBSan.

## Estrutura do repositório

```
core/            C11 — memória de tiles (TilePool, CoW, grade esparsa)
brush_engine/    C11 — motor de pincel proprietário (SIMD AVX2/NEON)
app_model/       C++20 — Documento, X-Sheet, Light Table, Fill Tool, UndoStack
ui_qt6/          C++20 — janela Qt 6 (viewport, X-Sheet vertical, menus)
tests/           suítes CTest (uma por subsistema)
cmake/           avisos de compilador + sanitizers
especifica_o_arquitetural_completa_do_software.md   especificação v1.2 (fonte da verdade)
```

## Decisões de arquitetura registradas

- **Timeline é VERTICAL e obrigatória** (spec §3.4.D, v1.2) — a UI nunca
  terá timeline horizontal descartável.
- **Desenho ≠ Exposição** (pilar 4): um `DrawingAsset` é exposto em N linhas
  da folha sem duplicar pixels.
- `CoreTile.ref_count` é `uint32_t` simples (ABI C++) com atomicidade via
  `__atomic_*`.
- Rust só como complemento pontual via FFI C.

## Documentação

A arquitetura completa está em
[`especifica_o_arquitetural_completa_do_software.md`](especifica_o_arquitetural_completa_do_software.md).

## Licença

Software proprietário — ver [`LICENSE`](LICENSE). © Estúdio Inkspoty.
