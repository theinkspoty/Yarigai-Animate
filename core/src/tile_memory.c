/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* TilePool (arenas + free-list lock-free com tag anti-ABA) e Copy-on-Write
 * de tiles com ref-counting atômico — spec §3.1.B/§3.1.C. */

#include "core/tile_memory.h"
#include "core/telemetry.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#if !(defined(__GNUC__) || defined(__clang__))
#error "Yarigai core/ requer GCC ou Clang (builtins atômicos __atomic_*)."
#endif

#define YA_ARENA_TILES 64u            /* 64 tiles = 8 MiB por arena          */
#define YA_FREE_EMPTY  0xFFFFFFFFu    /* sentinela de índice vazio           */

/* ref_count é uint32_t comum no struct (ABI C++); a atomicidade é feita
 * com builtins __atomic_* (equivalentes portáveis ao atomic_* do C11). */
#define YA_REFCOUNT_LOAD(p)    __atomic_load_n((p), __ATOMIC_RELAXED)
#define YA_REFCOUNT_STORE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELAXED)
#define YA_REFCOUNT_ADD(p, v)  __atomic_fetch_add((p), (v), __ATOMIC_ACQ_REL)
#define YA_REFCOUNT_SUB(p, v)  __atomic_fetch_sub((p), (v), __ATOMIC_ACQ_REL)

typedef struct YaTileArena {
    CoreTile* tiles;              /* YA_ARENA_TILES entradas                 */
    uint16_t* pixel_block;        /* YA_ARENA_TILES × YA_TILE_BYTES, 64B     */
    uint32_t capacity;
    _Atomic uint32_t free_count;  /* tiles na free-list desta arena          */
    _Atomic uint64_t free_head;   /* low32 = índice, high32 = tag (anti-ABA) */
    struct YaTileArena* next;     /* imutável após publicação               */
} YaTileArena;

struct YaTilePool {
    _Atomic(YaTileArena*) arena_head; /* publicação release/acquire          */
    atomic_flag grow_lock;            /* serializa só a criação de arenas    */
    _Atomic uint64_t arena_count;
};

/* ------------------------------------------------------- Free-list -------- */
/* Pilha de Treiber com cabeçalho etiquetado (índice + tag de 32 bits):
 * a tag invalida leituras obsoletas (problema ABA) porque os tiles são
 * reciclados continuamente durante a pintura. */

static void arena_push_free(YaTileArena* arena, uint32_t index)
{
    uint64_t old_head, new_head;
    do {
        old_head = atomic_load_explicit(&arena->free_head, memory_order_relaxed);
        arena->tiles[index].free_next = (uint32_t)(old_head & 0xFFFFFFFFu);
        new_head = (((old_head >> 32) + 1u) << 32) | (uint64_t)index;
    } while (!atomic_compare_exchange_weak_explicit(&arena->free_head, &old_head, new_head,
                                                    memory_order_release,
                                                    memory_order_relaxed));
    atomic_fetch_add_explicit(&arena->free_count, 1u, memory_order_relaxed);
}

static bool arena_pop_free(YaTileArena* arena, uint32_t* out_index)
{
    uint64_t old_head, new_head;
    uint32_t index = YA_FREE_EMPTY;
    uint32_t next  = YA_FREE_EMPTY;
    do {
        old_head = atomic_load_explicit(&arena->free_head, memory_order_acquire);
        index = (uint32_t)(old_head & 0xFFFFFFFFu);
        if (index == YA_FREE_EMPTY) {
            return false;
        }
        next = arena->tiles[index].free_next;
        new_head = (((old_head >> 32) + 1u) << 32) | (uint64_t)next;
    } while (!atomic_compare_exchange_weak_explicit(&arena->free_head, &old_head, new_head,
                                                    memory_order_acq_rel,
                                                    memory_order_acquire));
    atomic_fetch_sub_explicit(&arena->free_count, 1u, memory_order_relaxed);
    *out_index = index;
    return true;
}

/* ----------------------------------------------------------- Arenas ------- */

static YaTileArena* arena_create(void)
{
    YaTileArena* arena = (YaTileArena*)calloc(1, sizeof(YaTileArena));
    if (!arena) {
        return NULL;
    }
    arena->capacity = YA_ARENA_TILES;
    arena->tiles = (CoreTile*)malloc(sizeof(CoreTile) * YA_ARENA_TILES);
    arena->pixel_block = (uint16_t*)aligned_alloc(64, (size_t)YA_ARENA_TILES * YA_TILE_BYTES);
    if (!arena->tiles || !arena->pixel_block) {
        free(arena->tiles);
        free(arena->pixel_block);
        free(arena);
        return NULL;
    }

    /* Monta a free-list na ordem N-1 → 0 (topo = índice 0), single-thread. */
    uint64_t head = (uint64_t)YA_FREE_EMPTY; /* tag 0 */
    for (uint32_t i = YA_ARENA_TILES; i-- > 0;) {
        CoreTile* tile = &arena->tiles[i];
        tile->ref_count = 0;
        tile->flags = YA_TILE_FLAG_NONE;
        tile->tile_x = 0;
        tile->tile_y = 0;
        tile->arena = arena;
        tile->free_next = (uint32_t)(head & 0xFFFFFFFFu);
        tile->pixels = arena->pixel_block + ((size_t)i * YA_TILE_PIXELS * 4u);
        head = (uint64_t)i; /* tag permanece 0 */
    }
    atomic_store_explicit(&arena->free_head, head, memory_order_relaxed);
    atomic_store_explicit(&arena->free_count, YA_ARENA_TILES, memory_order_relaxed);
    return arena;
}

static void pool_lock(YaTilePool* pool)
{
    while (atomic_flag_test_and_set_explicit(&pool->grow_lock, memory_order_acquire)) {
        /* spin curto — criação de arena é rara */
    }
}

static void pool_unlock(YaTilePool* pool)
{
    atomic_flag_clear_explicit(&pool->grow_lock, memory_order_release);
}

/* ------------------------------------------------------------- Pool ------- */

YaTilePool* ya_pool_create(void)
{
    YaTilePool* pool = (YaTilePool*)calloc(1, sizeof(YaTilePool));
    if (!pool) {
        return NULL;
    }
    atomic_flag_clear(&pool->grow_lock);
    atomic_store_explicit(&pool->arena_head, (YaTileArena*)NULL, memory_order_relaxed);
    atomic_store_explicit(&pool->arena_count, 0u, memory_order_relaxed);
    return pool;
}

void ya_pool_destroy(YaTilePool* pool)
{
    if (!pool) {
        return;
    }
    YaTileArena* arena = atomic_load_explicit(&pool->arena_head, memory_order_acquire);
    while (arena) {
        YaTileArena* next = arena->next;
        uint32_t free_count = atomic_load_explicit(&arena->free_count, memory_order_relaxed);
        /* Sanidade: todo tile deveria estar livre (nenhum vazamento). */
        for (uint32_t i = 0; i < arena->capacity; i++) {
            if (YA_REFCOUNT_LOAD(&arena->tiles[i].ref_count) != 0) {
                ya_telemetry_dump(); /* vaza visível: active não chega a 0 */
                break;
            }
        }
        ya_telemetry_pool_shrunk((int64_t)arena->capacity,
                                 (int64_t)free_count,
                                 (int64_t)arena->capacity * (int64_t)(YA_TILE_BYTES + sizeof(CoreTile)));
        free(arena->pixel_block);
        free(arena->tiles);
        free(arena);
        arena = next;
    }
    free(pool);
}

static void tile_init_out(CoreTile* tile, int32_t tx, int32_t ty)
{
    tile->tile_x = tx;
    tile->tile_y = ty;
    tile->flags = YA_TILE_FLAG_NONE;
    YA_REFCOUNT_STORE(&tile->ref_count, 1u);
    memset(tile->pixels, 0, YA_TILE_BYTES); /* sempre zerado ao sair do pool */
    ya_telemetry_tile_acquired();
}

/* Tenta retirar um tile livre percorrendo as arenas publicadas. */
static bool pool_try_pop(YaTilePool* pool, int32_t tx, int32_t ty, CoreTile** out)
{
    uint32_t index;
    for (YaTileArena* arena = atomic_load_explicit(&pool->arena_head, memory_order_acquire);
         arena != NULL;
         arena = arena->next) {
        if (arena_pop_free(arena, &index)) {
            *out = &arena->tiles[index];
            tile_init_out(*out, tx, ty);
            return true;
        }
    }
    return false;
}

CoreTile* ya_pool_acquire(YaTilePool* pool, int32_t tx, int32_t ty)
{
    if (!pool) {
        return NULL;
    }
    CoreTile* tile = NULL;
    if (pool_try_pop(pool, tx, ty, &tile)) {
        return tile;
    }

    /* Caminho raro: nenhuma arena tem tile livre → cria mais uma. */
    pool_lock(pool);
    if (pool_try_pop(pool, tx, ty, &tile)) { /* revalida sob o lock */
        pool_unlock(pool);
        return tile;
    }
    YaTileArena* arena = arena_create();
    if (!arena) {
        pool_unlock(pool);
        return NULL;
    }
    ya_telemetry_pool_grew((int64_t)YA_ARENA_TILES,
                           (int64_t)YA_ARENA_TILES * (int64_t)(YA_TILE_BYTES + sizeof(CoreTile)));
    arena->next = atomic_load_explicit(&pool->arena_head, memory_order_relaxed);
    atomic_store_explicit(&pool->arena_head, arena, memory_order_release);
    atomic_fetch_add_explicit(&pool->arena_count, 1u, memory_order_relaxed);

    uint32_t index = YA_FREE_EMPTY;
    bool ok = arena_pop_free(arena, &index);
    pool_unlock(pool);
    if (!ok) {
        return NULL; /* não pode falhar: arena recém-criada com N tiles livres */
    }
    tile = &arena->tiles[index];
    tile_init_out(tile, tx, ty);
    return tile;
}

size_t ya_pool_arena_count(YaTilePool* pool)
{
    if (!pool) {
        return 0;
    }
    return (size_t)atomic_load_explicit(&pool->arena_count, memory_order_relaxed);
}

/* ------------------------------------------------------- Ref counting ------ */

CoreTile* ya_tile_retain(CoreTile* tile)
{
    if (tile) {
        YA_REFCOUNT_ADD(&tile->ref_count, 1u);
    }
    return tile;
}

void ya_tile_release(CoreTile* tile)
{
    if (!tile) {
        return;
    }
    if (YA_REFCOUNT_SUB(&tile->ref_count, 1u) == 1u) {
        YaTileArena* arena = tile->arena;
        uint32_t index = (uint32_t)(tile - arena->tiles);
        ya_telemetry_tile_released(); /* antes do push: conta como pooled */
        arena_push_free(arena, index); /* último acesso a `tile` */
    }
}

uint32_t ya_tile_ref_count(CoreTile* tile)
{
    if (!tile) {
        return 0;
    }
    return YA_REFCOUNT_LOAD(&tile->ref_count);
}

/* ----------------------------------------- Grade esparsa (hash + CoW) ----- */

#define YA_GRID_INITIAL_CAPACITY 64u

typedef enum GridState {
    YA_GRID_EMPTY = 0,
    YA_GRID_USED  = 1,
    YA_GRID_TOMB  = 2
} GridState;

typedef struct GridEntry {
    int32_t tx;
    int32_t ty;
    CoreTile* tile;
    uint8_t state;
} GridEntry;

struct YaTileGrid {
    YaTilePool* pool;
    GridEntry* entries;
    size_t capacity; /* potência de 2 */
    size_t live;
    size_t tombs;
};

static uint64_t grid_hash(int32_t tx, int32_t ty)
{
    uint64_t k = ((uint64_t)(uint32_t)tx << 32) | (uint32_t)ty;
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

/* Procura tx,ty. Retorna false só se não há slot utilizável (tabela cheia). */
static bool grid_find(const YaTileGrid* grid, int32_t tx, int32_t ty,
                      size_t* out_slot, bool* out_found)
{
    size_t mask = grid->capacity - 1u;
    size_t i = (size_t)grid_hash(tx, ty) & mask;
    size_t first_tomb = (size_t)-1;
    for (size_t n = 0; n < grid->capacity; n++) {
        const GridEntry* e = &grid->entries[i];
        if (e->state == YA_GRID_EMPTY) {
            *out_slot = (first_tomb != (size_t)-1) ? first_tomb : i;
            *out_found = false;
            return true;
        }
        if (e->state == YA_GRID_TOMB) {
            if (first_tomb == (size_t)-1) {
                first_tomb = i;
            }
        } else if (e->tx == tx && e->ty == ty) {
            *out_slot = i;
            *out_found = true;
            return true;
        }
        i = (i + 1u) & mask;
    }
    if (first_tomb != (size_t)-1) {
        *out_slot = first_tomb;
        *out_found = false;
        return true;
    }
    return false;
}

static void grid_rehash(YaTileGrid* grid, size_t new_capacity)
{
    GridEntry* old_entries = grid->entries;
    size_t old_capacity = grid->capacity;
    GridEntry* fresh = (GridEntry*)calloc(new_capacity, sizeof(GridEntry));
    if (!fresh) {
        return; /* OOM: mantém a tabela atual; novas inserções podem falhar */
    }
    grid->entries = fresh;
    grid->capacity = new_capacity;
    grid->tombs = 0;
    for (size_t i = 0; i < old_capacity; i++) {
        if (old_entries[i].state == YA_GRID_USED) {
            size_t slot;
            bool found;
            (void)grid_find(grid, old_entries[i].tx, old_entries[i].ty, &slot, &found);
            GridEntry* e = &grid->entries[slot];
            e->tx = old_entries[i].tx;
            e->ty = old_entries[i].ty;
            e->tile = old_entries[i].tile;
            e->state = YA_GRID_USED;
        }
    }
    free(old_entries);
}

static void grid_maybe_rehash(YaTileGrid* grid)
{
    if ((grid->live + grid->tombs + 1u) * 10u >= grid->capacity * 7u) {
        grid_rehash(grid, grid->capacity * 2u);
    }
}

/* Insere assumindo a propriedade de UMA referência do chamador.
 * Em caso de falha (tabela cheia), NÃO altera as refs — o chamador desfaz. */
static bool grid_store_take(YaTileGrid* grid, int32_t tx, int32_t ty, CoreTile* tile)
{
    grid_maybe_rehash(grid);
    size_t slot;
    bool found;
    if (!grid_find(grid, tx, ty, &slot, &found)) {
        return false;
    }
    GridEntry* e = &grid->entries[slot];
    if (found) {
        if (e->tile == tile) {
            ya_tile_release(tile); /* mesma cel: devolve a ref excedente */
        } else {
            ya_tile_release(e->tile);
            e->tile = tile;
        }
    } else {
        if (e->state == YA_GRID_TOMB) {
            grid->tombs--;
        }
        e->tx = tx;
        e->ty = ty;
        e->tile = tile;
        e->state = YA_GRID_USED;
        grid->live++;
    }
    return true;
}

YaTileGrid* ya_grid_create(YaTilePool* pool)
{
    if (!pool) {
        return NULL;
    }
    YaTileGrid* grid = (YaTileGrid*)calloc(1, sizeof(YaTileGrid));
    if (!grid) {
        return NULL;
    }
    grid->pool = pool;
    grid->entries = (GridEntry*)calloc(YA_GRID_INITIAL_CAPACITY, sizeof(GridEntry));
    if (!grid->entries) {
        free(grid);
        return NULL;
    }
    grid->capacity = YA_GRID_INITIAL_CAPACITY;
    return grid;
}

static void grid_release_all(YaTileGrid* grid)
{
    for (size_t i = 0; i < grid->capacity; i++) {
        if (grid->entries[i].state == YA_GRID_USED) {
            ya_tile_release(grid->entries[i].tile);
            grid->entries[i].tile = NULL;
            grid->entries[i].state = YA_GRID_EMPTY;
        } else {
            grid->entries[i].state = YA_GRID_EMPTY;
        }
    }
    grid->live = 0;
    grid->tombs = 0;
}

void ya_grid_clear(YaTileGrid* grid)
{
    if (!grid) {
        return;
    }
    grid_release_all(grid);
}

void ya_grid_destroy(YaTileGrid* grid)
{
    if (!grid) {
        return;
    }
    grid_release_all(grid);
    free(grid->entries);
    free(grid);
}

YaTileGrid* ya_grid_clone(const YaTileGrid* src)
{
    if (!src) {
        return NULL;
    }
    YaTileGrid* dst = ya_grid_create(src->pool);
    if (!dst) {
        return NULL;
    }
    for (size_t i = 0; i < src->capacity; i++) {
        if (src->entries[i].state == YA_GRID_USED) {
            ya_grid_insert(dst, src->entries[i].tile); /* retém a mesma célula */
        }
    }
    return dst;
}

CoreTile* ya_grid_peek(YaTileGrid* grid, int32_t tx, int32_t ty)
{
    if (!grid) {
        return NULL;
    }
    size_t slot;
    bool found;
    if (!grid_find(grid, tx, ty, &slot, &found) || !found) {
        return NULL;
    }
    return grid->entries[slot].tile;
}

const uint16_t* ya_grid_peek_pixels(const YaTileGrid* grid, int32_t tx, int32_t ty)
{
    if (!grid) {
        return NULL;
    }
    size_t slot;
    bool found;
    if (!grid_find(grid, tx, ty, &slot, &found) || !found) {
        return NULL;
    }
    return grid->entries[slot].tile->pixels;
}

void ya_grid_insert(YaTileGrid* grid, CoreTile* tile)
{
    if (!grid || !tile) {
        return;
    }
    size_t slot;
    bool found;
    if (grid_find(grid, tile->tile_x, tile->tile_y, &slot, &found)) {
        GridEntry* e = &grid->entries[slot];
        if (found && e->tile == tile) {
            return; /* já associado: no-op (sem retenção extra) */
        }
    }
    grid_maybe_rehash(grid);
    ya_tile_retain(tile);
    if (!grid_store_take(grid, tile->tile_x, tile->tile_y, tile)) {
        ya_tile_release(tile); /* falhou: desfaz a retenção */
    }
}

void ya_grid_remove(YaTileGrid* grid, int32_t tx, int32_t ty)
{
    if (!grid) {
        return;
    }
    size_t slot;
    bool found;
    if (!grid_find(grid, tx, ty, &slot, &found) || !found) {
        return;
    }
    GridEntry* e = &grid->entries[slot];
    ya_tile_release(e->tile);
    e->tile = NULL;
    e->state = YA_GRID_TOMB;
    grid->live--;
    grid->tombs++;
}

uint16_t* ya_grid_acquire_write(YaTileGrid* grid, int32_t tx, int32_t ty,
                                bool create_if_empty)
{
    if (!grid) {
        return NULL;
    }
    size_t slot;
    bool found;
    if (!grid_find(grid, tx, ty, &slot, &found)) {
        return NULL; /* tabela cheia (só possível com OOM em rehash) */
    }
    if (!found) {
        if (!create_if_empty) {
            return NULL;
        }
        CoreTile* fresh = ya_pool_acquire(grid->pool, tx, ty); /* ref = 1 */
        if (!fresh) {
            return NULL;
        }
        if (!grid_store_take(grid, tx, ty, fresh)) {
            ya_tile_release(fresh); /* falhou: desfaz a ref do chamador */
            return NULL;
        }
        return fresh->pixels;
    }

    CoreTile* tile = grid->entries[slot].tile;
    if (YA_REFCOUNT_LOAD(&tile->ref_count) > 1u) {
        /* Copy-on-Write (spec §3.1.C): alguém mais usa este tile — clone. */
        CoreTile* clone = ya_pool_acquire(grid->pool, tx, ty);
        if (!clone) {
            return NULL; /* sem memória: não destrói o dado compartilhado */
        }
        memcpy(clone->pixels, tile->pixels, YA_TILE_BYTES);
        clone->flags = tile->flags;
        ya_tile_release(tile);               /* solta a ref antiga do grid */
        grid->entries[slot].tile = clone;    /* transfere a ref nova       */
        tile = clone;
    }
    return tile->pixels;
}

size_t ya_grid_tile_count(const YaTileGrid* grid)
{
    if (!grid) {
        return 0;
    }
    return grid->live;
}
