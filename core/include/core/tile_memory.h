/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Camada 1: memória de tiles — TilePool com arenas, free-list lock-free
 * (índice + tag anti-ABA em uint64) e Copy-on-Write com ref-counting atômico.
 *
 * Concorrência:
 *   - YaTilePool: thread-safe (alocação/devolução de CoreTile).
 *   - YaTileGrid: NÃO thread-safe — uma grade por thread ou sincronização
 *     externa (camada app_model é dona das grades).
 *
 * Convenção de referências (spec §3.1.C):
 *   - ya_pool_acquire devolve tile com ref_count == 1 (propriedade do chamador).
 *   - ya_grid_insert RETÉM o tile (a grade guarda exatamente 1 ref por célula).
 *   - ya_grid_peek devolve empréstimo SEM retenção — retenha antes de guardar.
 *   - ya_grid_acquire_write transfere a ref ao grid nos caminhos de criação/CoW. */

#ifndef YARIGAI_CORE_TILE_MEMORY_H
#define YARIGAI_CORE_TILE_MEMORY_H

#include "core/types.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Dimensões do tile (spec §3.1.B): 128×128 px × 4 canais × 16 bits = 128 KiB,
 * alinhados em 64 bytes para leitura direta por registradores AVX2/NEON. */
#define YA_TILE_SIZE    128u
#define YA_TILE_PIXELS  (YA_TILE_SIZE * YA_TILE_SIZE)            /* 16384      */
#define YA_TILE_BYTES   (YA_TILE_PIXELS * 4u * sizeof(uint16_t)) /* 131072     */

/* Flags de CoreTile */
#define YA_TILE_FLAG_NONE       0x0u
#define YA_TILE_FLAG_DIRTY      0x1u
#define YA_TILE_FLAG_COMPRESSED 0x2u

struct YaTileArena; /* definida em tile_memory.c (uso interno do pool) */

typedef struct CoreTile {
    uint32_t ref_count;          /* atômico — acesso SÓ via ya_tile_retain/release
                                    (tipo simples p/ compatibilidade C++ no ABI) */
    uint32_t flags;
    int32_t tile_x;              /* coordenada na grade do canvas */
    int32_t tile_y;
    uint16_t* pixels;            /* 128×128×4 uint16_t, alinhado 64 bytes */
    uint32_t free_next;          /* uso interno do pool */
    struct YaTileArena* arena;   /* uso interno do pool */
} CoreTile;

/* ---------------------------------------------------------------- Pool ---- */
typedef struct YaTilePool YaTilePool;

YaTilePool* ya_pool_create(void);
/* Exige que nenhum tile do pool esteva em uso (ref_count == 0). */
void ya_pool_destroy(YaTilePool* pool);
/* Retira um tile zerado com ref_count == 1 e coordenadas (tx, ty). */
CoreTile* ya_pool_acquire(YaTilePool* pool, int32_t tx, int32_t ty);
size_t ya_pool_arena_count(YaTilePool* pool);

/* ------------------------------------------------------ Ref counting ------ */
CoreTile* ya_tile_retain(CoreTile* tile);   /* devolve o próprio tile (ou NULL) */
void ya_tile_release(CoreTile* tile);       /* ao chegar a 0, volta ao pool     */
uint32_t ya_tile_ref_count(CoreTile* tile); /* leitura para testes/debug        */

/* ------------------------------------- Grade esparsa de tiles (CoW) ------- */
typedef struct YaTileGrid YaTileGrid;

YaTileGrid* ya_grid_create(YaTilePool* pool);
void ya_grid_destroy(YaTileGrid* grid);
void ya_grid_clear(YaTileGrid* grid);

/* Empréstimo do tile (sem retenção) ou NULL. */
CoreTile* ya_grid_peek(YaTileGrid* grid, int32_t tx, int32_t ty);
/* Pixels só-leitura ou NULL. */
const uint16_t* ya_grid_peek_pixels(const YaTileGrid* grid, int32_t tx, int32_t ty);
/* Insere/associou RETENDO `tile` (mesmo tile em duas grades = cel duplicada,
 * exatamente como a spec descreve ao avançar na X-Sheet). */
void ya_grid_insert(YaTileGrid* grid, CoreTile* tile);
/* Desassocia e solta a ref do grid. */
void ya_grid_remove(YaTileGrid* grid, int32_t tx, int32_t ty);

/* Aquisição para escrita com Copy-on-Write (spec §3.1.C):
 *   - inexistente + create_if_empty → cria tile zerado;
 *   - inexistente + !create_if_empty → NULL;
 *   - existente com ref_count > 1 → clona antes de devolver os pixels. */
uint16_t* ya_grid_acquire_write(YaTileGrid* grid, int32_t tx, int32_t ty,
                                bool create_if_empty);

/* Clone barato para o histórico de Undo (spec §3.1.C/§3.4): cria uma nova
 * grade compartilhando os MESMOS tiles (refs incrementadas) — custo O(tiles)
 * em referências, ZERO cópia de pixels. A cópia real de 128 KiB acontece só
 * se/ quando cada tile for escrito (Copy-on-Write em ya_grid_acquire_write).
 * Devolve NULL em OOM (o chamador mantém o estado atual). */
YaTileGrid* ya_grid_clone(const YaTileGrid* src);

size_t ya_grid_tile_count(const YaTileGrid* grid);

#ifdef __cplusplus
}
#endif

#endif /* YARIGAI_CORE_TILE_MEMORY_H */
