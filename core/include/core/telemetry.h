/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Telemetria determinística de memória (spec §4.4): contadores atômicos
 * globais para provar ausência de vazamentos de tiles ao fechar o documento.
 *
 * Nota de ABI: os contadores são expostos como int64_t simples (não _Atomic)
 * para que este cabeçalho também compile em C++ (app_model/ ui_qt6/).
 * A atomicidade é garantida na implementação em C. */

#ifndef YARIGAI_CORE_TELEMETRY_H
#define YARIGAI_CORE_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Consulta (cualquer camada pode ler) -------------------------------- */
int64_t ya_telemetry_active_tiles(void);    /* tiles com ref_count > 0 em uso  */
int64_t ya_telemetry_pooled_tiles(void);    /* tiles livres nas free-lists     */
int64_t ya_telemetry_allocated_tiles(void); /* tiles criados do sistema (total)*/
int64_t ya_telemetry_allocated_bytes(void); /* bytes de pixels já alocados     */

/* Zera contadores (somente para testes/isolamento entre casos). */
void ya_telemetry_reset(void);

/* true se nenhum tile está em uso e nada permanece alocado — o "assert"
 * determinístico de fechamento de documento (spec §4.4). */
bool ya_telemetry_all_zero(void);

/* Despeja os contadores em stderr (debug de vazamentos). */
void ya_telemetry_dump(void);

/* --- Uso interno do TilePool (não chamar de fora de core/) --------------- */
void ya_telemetry_pool_grew(int64_t n_tiles, int64_t bytes); /* allocated+=n, bytes+=, pooled+=n */
void ya_telemetry_pool_shrunk(int64_t n_tiles, int64_t n_free, int64_t bytes);
void ya_telemetry_tile_acquired(void); /* pooled--, active++ */
void ya_telemetry_tile_released(void); /* active--,  pooled++ */

#ifdef __cplusplus
}
#endif

#endif /* YARIGAI_CORE_TELEMETRY_H */
