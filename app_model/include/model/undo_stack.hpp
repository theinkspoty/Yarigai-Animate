/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Histórico de Undo baseado em Copy-on-Write (spec §3.4 + §4.1).
 *
 * Cada entrada guarda um CLONE de grade (ya_grid_clone) que retém os MESMOS
 * tiles — custo O(tiles) em referências, zero cópia de pixels. A cópia real
 * de 128 KiB/tile acontece só na escrita seguinte, pelo CoW do core/.
 *
 * Entradas são TAGGADAS com o dono (`owner` = asset_id do desenho): cada
 * edição mexe em exatamente UM desenho, então um estado histórico é um par
 * (dono, grade). O Documento resolve o dono ao aplicar undo/redo — assim
 * desfazer funciona mesmo com o playhead em outro frame (Fase 3, X-Sheet).
 *
 * Orçamento (spec §4.1): as grades retidas são limitadas por bytes lógicos
 * (tiles × YA_TILE_BYTES). Ao estourar o teto, as entradas mais ANTIGAS são
 * descartadas. A troca por LZ4 em arquivo de swap (archive_io, Fase 4)
 * substituirá este descarte — ver roadmap no .md da spec. */

#pragma once

#include "model/xsheet_timeline.hpp"

extern "C" {
#include "core/tile_memory.h"
}

#include <cstddef>
#include <cstdint>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace model {

/* Tipo do estado histórico. */
enum class UndoKind : std::uint8_t {
    Grid = 0, /* cópia de grade (traço, balde)              */
    Sheet     /* estrutura da folha + rótulos (edição X-Sheet) */
};

/* Snapshot estrutural: a X-Sheet inteira + os rótulos dos desenhos. A folha
 * é minúscula perto dos tiles (strings + vetores), então copiar tudo por
 * edição é mais simples e correto que operações inversas por célula. */
struct SheetSnapshot {
    XSheet sheet;
    std::vector<std::pair<std::uint64_t, std::string>> labels;
};

/* Um estado histórico pertencente a um desenho (asset_id). */
struct UndoEntry {
    YaTileGrid* grid = nullptr; /* snapshot de pixels (kind == Grid)         */
    std::uint64_t owner = 0;     /* DrawingAsset::asset_id dono desta grade   */
    /* Kind distingue edição de PIXEL (traço/balde) de edição ESTRUTURAL da
     * folha (expor/limpar/marcar/renomear — §3.3.A). */
    UndoKind kind = UndoKind::Grid;
    SheetSnapshot* sheet = nullptr; /* snapshot estrutural (kind == Sheet)    */
};

class UndoStack {
public:
    /* Teto padrão: 512 MiB de histórico lógico (spec §4.1 sugere 4 GB;
     * 512 MiB cabe em máquinas de estúdio menores e é configurável). */
    static constexpr std::size_t kDefaultBudgetBytes = 512ull * 1024ull * 1024ull;

    explicit UndoStack(std::size_t budget_bytes = kDefaultBudgetBytes)
        : budget_(budget_bytes)
    {
    }

    ~UndoStack() { clear(); }

    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;

    /* Registra o estado do desenho ANTES de uma edição (chamar no início do
     * traço). Um novo registro descarta o ramo de Refazer. Em OOM no clone,
     * não há entrada nova (o estado atual fica intacto). */
    void push(YaTileGrid* live, std::uint64_t owner)
    {
        if (!live) {
            return;
        }
        dropRedo(); /* ramo futuro inválido por uma nova edição */
        if (YaTileGrid* snap = ya_grid_clone(live)) {
            undo_.push_back(UndoEntry{snap, owner});
        }
        enforceBudget();
    }

    /* Registra a estrutura da folha + rótulos ANTES de uma edição
     * estrutural. Toma posse de `snap` (pode ser nullptr em OOM — nesse caso
     * devolve false e o chamador NÃO deve mutar, para não perder undo). */
    bool pushSheet(SheetSnapshot* snap)
    {
        if (!snap) {
            return false;
        }
        dropRedo();
        undo_.push_back(UndoEntry{nullptr, 0, UndoKind::Sheet, snap});
        enforceBudget();
        return true;
    }

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::size_t undoDepth() const { return undo_.size(); }
    std::size_t redoDepth() const { return redo_.size(); }

    /* Transfere a entrada de topo para o chamador (que a aplica ao dono). */
    UndoEntry popUndo()
    {
        UndoEntry e{nullptr, 0};
        if (!undo_.empty()) {
            e = undo_.back();
            undo_.pop_back();
        }
        return e;
    }

    UndoEntry popRedo()
    {
        UndoEntry e{nullptr, 0};
        if (!redo_.empty()) {
            e = redo_.back();
            redo_.pop_back();
        }
        return e;
    }

    /* Inserção de entrada JÁ de posse do chamador (caminhos de undo/redo —
     * não clona e não descarta o ramo de Refazer). */
    void pushUndoOwned(const UndoEntry& e)
    {
        if (e.grid || e.sheet) {
            undo_.push_back(e);
            enforceBudget();
        }
    }

    void pushRedoOwned(const UndoEntry& e)
    {
        if (e.grid || e.sheet) {
            redo_.push_back(e);
        }
    }

    /* Bytes lógicos retidos (tiles × 128 KiB + estruturas) nos dois ramos. */
    std::size_t storedBytes() const
    {
        std::size_t total = 0;
        for (const UndoEntry& e : undo_) {
            total += bytesOf(e);
        }
        for (const UndoEntry& e : redo_) {
            total += bytesOf(e);
        }
        return total;
    }

    /* Snapshots descartados pelo orçamento (Fase 4: troca LZ4 em swap). */
    std::size_t evictedSnapshots() const { return evicted_; }

    void setBudget(std::size_t budget_bytes)
    {
        budget_ = budget_bytes;
        enforceBudget();
    }

    /* Destroi todas as grades/snapshots retidos (chamar antes de destruir
     * os assets). */
    void clear()
    {
        for (const UndoEntry& e : undo_) {
            destroyEntry(e);
        }
        for (const UndoEntry& e : redo_) {
            destroyEntry(e);
        }
        undo_.clear();
        redo_.clear();
        evicted_ = 0;
    }

private:
    static void destroyEntry(const UndoEntry& e)
    {
        if (e.kind == UndoKind::Sheet) {
            delete e.sheet;
        } else {
            ya_grid_destroy(e.grid);
        }
    }

    static std::size_t bytesOf(const UndoEntry& e)
    {
        if (e.kind == UndoKind::Sheet) {
            if (!e.sheet) {
                return 0;
            }
            std::size_t total = sizeof(SheetSnapshot);
            const XSheet& s = e.sheet->sheet;
            for (std::size_t i = 0; i < s.trackCount(); i++) {
                const XSheetTrack* t = s.trackAt(i);
                if (!t) {
                    continue;
                }
                total += sizeof(XSheetTrack) + t->name.capacity() +
                         t->cells.size() * sizeof(ExposureCell);
                for (const ExposureCell& c : t->cells) {
                    total += c.action_memo.capacity();
                }
            }
            for (const auto& [id, label] : e.sheet->labels) {
                total += sizeof(id) + label.capacity();
            }
            return total;
        }
        return e.grid ? ya_grid_tile_count(e.grid) *
                            static_cast<std::size_t>(YA_TILE_BYTES)
                      : 0;
    }

    void dropRedo()
    {
        for (const UndoEntry& e : redo_) {
            destroyEntry(e);
        }
        redo_.clear();
    }

    /* Spec §4.1: ao exceder o teto, descarta as entradas mais antigas
     * (o swap LZ4 da Fase 4 as comprimirá em disco em vez de descartar). */
    void enforceBudget()
    {
        while (storedBytes() > budget_ && !undo_.empty()) {
            destroyEntry(undo_.front());
            undo_.erase(undo_.begin());
            evicted_++;
        }
    }

    std::vector<UndoEntry> undo_;
    std::vector<UndoEntry> redo_;
    std::size_t budget_;
    std::size_t evicted_ = 0;
};

} // namespace model
