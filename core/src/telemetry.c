/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Telemetria atômica global de memória de tiles (spec §4.4). */

#include "core/telemetry.h"

#include <stdatomic.h>
#include <stdio.h>

static _Atomic int64_t g_active_tiles    = 0;
static _Atomic int64_t g_pooled_tiles    = 0;
static _Atomic int64_t g_allocated_tiles = 0;
static _Atomic int64_t g_allocated_bytes = 0;

int64_t ya_telemetry_active_tiles(void)
{
    return atomic_load_explicit(&g_active_tiles, memory_order_relaxed);
}

int64_t ya_telemetry_pooled_tiles(void)
{
    return atomic_load_explicit(&g_pooled_tiles, memory_order_relaxed);
}

int64_t ya_telemetry_allocated_tiles(void)
{
    return atomic_load_explicit(&g_allocated_tiles, memory_order_relaxed);
}

int64_t ya_telemetry_allocated_bytes(void)
{
    return atomic_load_explicit(&g_allocated_bytes, memory_order_relaxed);
}

void ya_telemetry_reset(void)
{
    atomic_store_explicit(&g_active_tiles, 0, memory_order_relaxed);
    atomic_store_explicit(&g_pooled_tiles, 0, memory_order_relaxed);
    atomic_store_explicit(&g_allocated_tiles, 0, memory_order_relaxed);
    atomic_store_explicit(&g_allocated_bytes, 0, memory_order_relaxed);
}

bool ya_telemetry_all_zero(void)
{
    return ya_telemetry_active_tiles() == 0 &&
           ya_telemetry_pooled_tiles() == 0 &&
           ya_telemetry_allocated_tiles() == 0 &&
           ya_telemetry_allocated_bytes() == 0;
}

void ya_telemetry_dump(void)
{
    fprintf(stderr,
            "[yarigai-telemetry] active=%lld pooled=%lld allocated=%lld bytes=%lld\n",
            (long long)ya_telemetry_active_tiles(),
            (long long)ya_telemetry_pooled_tiles(),
            (long long)ya_telemetry_allocated_tiles(),
            (long long)ya_telemetry_allocated_bytes());
}

void ya_telemetry_pool_grew(int64_t n_tiles, int64_t bytes)
{
    atomic_fetch_add_explicit(&g_allocated_tiles, n_tiles, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_allocated_bytes, bytes, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_pooled_tiles, n_tiles, memory_order_relaxed);
}

void ya_telemetry_pool_shrunk(int64_t n_tiles, int64_t n_free, int64_t bytes)
{
    atomic_fetch_sub_explicit(&g_pooled_tiles, n_free, memory_order_relaxed);
    atomic_fetch_sub_explicit(&g_allocated_tiles, n_tiles, memory_order_relaxed);
    atomic_fetch_sub_explicit(&g_allocated_bytes, bytes, memory_order_relaxed);
}

void ya_telemetry_tile_acquired(void)
{
    atomic_fetch_sub_explicit(&g_pooled_tiles, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_active_tiles, 1, memory_order_relaxed);
}

void ya_telemetry_tile_released(void)
{
    atomic_fetch_sub_explicit(&g_active_tiles, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_pooled_tiles, 1, memory_order_relaxed);
}
