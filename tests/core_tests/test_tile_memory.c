/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Testes do núcleo: TilePool, ref-counting, Copy-on-Write, grade esparsa,
 * estresse multithread e telemetria de vazamentos (spec §3.1 e §4.4). */

#include "core/telemetry.h"
#include "core/tile_memory.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "  FALHOU (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

/* ------------------------------------------------------------ pool básico -- */
static void test_pool_basico(void)
{
    printf("[pool] aquisicao, zeramento, ref counting e reutilizacao\n");
    YaTilePool* pool = ya_pool_create();
    CHECK(pool != NULL);

    CoreTile* t = ya_pool_acquire(pool, 3, 7);
    CHECK(t != NULL);
    CHECK(ya_tile_ref_count(t) == 1);
    CHECK(t->tile_x == 3 && t->tile_y == 7);
    CHECK(t->pixels != NULL);
    CHECK(((uintptr_t)t->pixels % 64u) == 0u); /* alinhamento AVX2 (spec §3.1.B) */

    int all_zero = 1;
    for (size_t i = 0; i < (size_t)YA_TILE_PIXELS * 4u; i++) {
        if (t->pixels[i] != 0) {
            all_zero = 0;
            break;
        }
    }
    CHECK(all_zero == 1);
    CHECK(ya_telemetry_active_tiles() == 1);
    CHECK(ya_pool_arena_count(pool) == 1);
    CHECK(ya_telemetry_allocated_tiles() == 64);
    CHECK(ya_telemetry_pooled_tiles() == 63);

    ya_tile_retain(t);
    CHECK(ya_tile_ref_count(t) == 2);
    ya_tile_release(t);
    CHECK(ya_tile_ref_count(t) == 1);
    ya_tile_release(t);
    CHECK(ya_tile_ref_count(t) == 0);
    CHECK(ya_telemetry_active_tiles() == 0);
    CHECK(ya_telemetry_pooled_tiles() == 64);

    /* Reutilização LIFO: tile devolvido volta zerado na próxima aquisição. */
    CoreTile* t2 = ya_pool_acquire(pool, 3, 7);
    CHECK(t2 == t);
    CHECK(t2->pixels[0] == 0);
    ya_tile_release(t2);

    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

/* ------------------------------------------------------- CoW e cels ------- */
static void test_grid_cow(void)
{
    printf("[grid] copia-em-escrita (Copy-on-Write)\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* g1 = ya_grid_create(pool);
    YaTileGrid* g2 = ya_grid_create(pool);
    CHECK(g1 && g2);

    uint16_t* p1 = ya_grid_acquire_write(g1, 0, 0, true);
    CHECK(p1 != NULL);
    for (int i = 0; i < 64; i++) {
        p1[i] = 1000;
    }
    CHECK(ya_grid_tile_count(g1) == 1);
    CHECK(ya_grid_acquire_write(g1, 9, 9, false) == NULL); /* create_if_empty */

    CoreTile* original = ya_grid_peek(g1, 0, 0);
    CHECK(original != NULL);
    CHECK(ya_tile_ref_count(original) == 1);

    /* Duplicação de cel: mesmo tile em duas grades (ref = 2), sem cópia de
     * pixels — exatamente o mecanismo da X-Sheet (spec §1.1 pilar 4). */
    ya_grid_insert(g2, original);
    CHECK(ya_tile_ref_count(original) == 2);

    /* Escrita em g1 dispara CoW: g2 mantém o original intacto. */
    uint16_t* p1b = ya_grid_acquire_write(g1, 0, 0, true);
    CHECK(p1b != NULL);
    CHECK(p1b != p1);
    CHECK(ya_grid_peek(g1, 0, 0) != original);
    for (int i = 0; i < 64; i++) {
        p1b[i] = 2000;
    }

    const uint16_t* p2 = ya_grid_peek_pixels(g2, 0, 0);
    CHECK(p2 != NULL);
    CHECK(p2[0] == 1000); /* dado original preservado */
    CHECK(ya_tile_ref_count(original) == 1);

    /* Segunda escrita em g1: ref voltou a 1 → sem novo clone. */
    uint16_t* p1c = ya_grid_acquire_write(g1, 0, 0, true);
    CHECK(p1c == p1b);
    CHECK(p1c[0] == 2000);

    ya_grid_destroy(g1);
    ya_grid_destroy(g2);
    CHECK(ya_telemetry_active_tiles() == 0);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

/* ------------------------------------------- cel compartilhada (3 grades) - */
static void test_grid_cel_compartilhada(void)
{
    printf("[grid] cel compartilhada entre tres grades\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* g1 = ya_grid_create(pool);
    YaTileGrid* g2 = ya_grid_create(pool);
    YaTileGrid* g3 = ya_grid_create(pool);

    uint16_t* p1 = ya_grid_acquire_write(g1, 2, 2, true);
    CHECK(p1 != NULL);
    p1[0] = 42;

    CoreTile* cel = ya_grid_peek(g1, 2, 2);
    ya_grid_insert(g2, cel);
    ya_grid_insert(g3, cel);
    CHECK(ya_tile_ref_count(cel) == 3);

    /* Escrita em g1 clona; g2 e g3 continuam apontando para o MESMO tile. */
    uint16_t* p1b = ya_grid_acquire_write(g1, 2, 2, true);
    CHECK(p1b != p1);
    CHECK(ya_grid_peek(g2, 2, 2) == ya_grid_peek(g3, 2, 2));
    CHECK(ya_grid_peek(g1, 2, 2) != ya_grid_peek(g2, 2, 2));
    CHECK(ya_tile_ref_count(cel) == 2); /* g2 + g3 */
    CHECK(ya_grid_peek_pixels(g2, 2, 2)[0] == 42);

    ya_grid_clear(g2);
    CHECK(ya_grid_tile_count(g2) == 0);
    CHECK(ya_tile_ref_count(cel) == 1); /* só g3 */
    CHECK(ya_grid_peek_pixels(g3, 2, 2)[0] == 42);

    ya_grid_destroy(g1);
    ya_grid_destroy(g2);
    ya_grid_destroy(g3);
    CHECK(ya_telemetry_active_tiles() == 0);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

/* --------------------------------------------------- grade esparsa -------- */
static void test_grid_esparso(void)
{
    printf("[grid] coordenadas esparsas e remocao\n");
    YaTilePool* pool = ya_pool_create();
    YaTileGrid* g = ya_grid_create(pool);

    const int32_t coords[][2] = {
        {0, 0}, {1000000, -1000000}, {-500, 77}, {4096, 4096}, {-1, -1}
    };
    const size_t n = sizeof(coords) / sizeof(coords[0]);
    for (size_t i = 0; i < n; i++) {
        uint16_t* p = ya_grid_acquire_write(g, coords[i][0], coords[i][1], true);
        CHECK(p != NULL);
        p[0] = (uint16_t)(i + 1);
    }
    CHECK(ya_grid_tile_count(g) == n);
    for (size_t i = 0; i < n; i++) {
        const uint16_t* p = ya_grid_peek_pixels(g, coords[i][0], coords[i][1]);
        CHECK(p != NULL && p[0] == (uint16_t)(i + 1));
    }

    CHECK(ya_grid_peek(g, 12345, 54321) == NULL);

    ya_grid_remove(g, 1000000, -1000000);
    CHECK(ya_grid_tile_count(g) == n - 1);
    CHECK(ya_grid_peek(g, 1000000, -1000000) == NULL);
    /* Coordenada removida pode ser recriada. */
    uint16_t* p = ya_grid_acquire_write(g, 1000000, -1000000, true);
    CHECK(p != NULL && p[0] == 0);
    CHECK(ya_grid_tile_count(g) == n);

    /* Muitas inserções forçam rehash (fator de carga 0.7).
     * i = 1..500 evita (0,0), já existente nas coordenadas iniciais. */
    for (int32_t i = 1; i <= 500; i++) {
        CHECK(ya_grid_acquire_write(g, i, -i, true) != NULL);
    }
    CHECK(ya_grid_tile_count(g) == n + 500);

    ya_grid_destroy(g);
    CHECK(ya_telemetry_active_tiles() == 0);
    ya_pool_destroy(pool);
    CHECK(ya_telemetry_all_zero());
}

/* ------------------------------------------------- estresse multithread --- */
#define STRESS_THREADS 8
#define STRESS_ITERS   5000

static YaTilePool* g_stress_pool = NULL;

static void* stress_worker_real(void* arg)
{
    unsigned seed = (unsigned)(uintptr_t)arg * 2654435761u + 1u;
    for (int i = 0; i < STRESS_ITERS; i++) {
        seed = seed * 1103515245u + 12345u;
        int32_t tx = (int32_t)((seed >> 16) % 64u);
        int32_t ty = (int32_t)((seed >> 8) % 64u);
        CoreTile* t = ya_pool_acquire(g_stress_pool, tx, ty);
        if (!t) {
            g_failures++;
            return NULL;
        }
        /* Invariante: tile exclusivo desta thread e sempre zerado na saída
         * do pool — pega corrupção de free-list/reuso sob concorrência. */
        if (t->pixels[0] != 0 || t->pixels[16383] != 0) {
            g_failures++;
        }
        if (ya_tile_ref_count(t) != 1) {
            g_failures++;
        }
        t->pixels[0] = (uint16_t)(i + 1);
        ya_tile_release(t);
    }
    return NULL;
}

static void test_stress_threads(void)
{
    printf("[pool] estresse: %d threads x %d aquisicoes\n", STRESS_THREADS, STRESS_ITERS);
    g_stress_pool = ya_pool_create();
    CHECK(g_stress_pool != NULL);

    pthread_t threads[STRESS_THREADS];
    for (uintptr_t i = 0; i < STRESS_THREADS; i++) {
        CHECK(pthread_create(&threads[i], NULL, stress_worker_real, (void*)i) == 0);
    }
    for (int i = 0; i < STRESS_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }

    CHECK(ya_telemetry_active_tiles() == 0);
    CHECK(ya_telemetry_pooled_tiles() == ya_telemetry_allocated_tiles());
    CHECK(ya_telemetry_allocated_tiles() % 64 == 0);
    printf("        arenas=%zu tiles=%lld\n",
           ya_pool_arena_count(g_stress_pool),
           (long long)ya_telemetry_allocated_tiles());

    ya_pool_destroy(g_stress_pool);
    g_stress_pool = NULL;
    CHECK(ya_telemetry_all_zero());
}

int main(void)
{
    printf("Yarigai — testes do núcleo (Estúdio Inkspoty)\n");
    ya_telemetry_reset();

    test_pool_basico();
    test_grid_cow();
    test_grid_cel_compartilhada();
    test_grid_esparso();
    test_stress_threads();

    if (g_failures != 0) {
        fprintf(stderr, "\nFALHOU: %d verificacao(oes)\n", g_failures);
        return 1;
    }
    printf("\nOK — todos os testes do núcleo passaram.\n");
    return 0;
}
