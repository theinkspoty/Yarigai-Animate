/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty. */
/* Primitivos compartilhados por core/ e brush_engine/ (sem dependências de Qt). */

#ifndef YARIGAI_CORE_TYPES_H
#define YARIGAI_CORE_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Pixel: 16 bits por canal (uint16_t), 4 canais = 8 bytes por pixel.
 * Internamente os tiles usam Premultiplied Alpha; a exportação converte
 * para Straight Alpha conforme configuração do estúdio (ver spec §3.1.A).
 * ------------------------------------------------------------------------ */
typedef struct YaRGBA16 {
    uint16_t r;
    uint16_t g;
    uint16_t b;
    uint16_t a;
} YaRGBA16;

typedef enum YaPixelFormat {
    YA_PIXEL_RGBA16_PREMUL   = 0,
    YA_PIXEL_RGBA16_STRAIGHT = 1
} YaPixelFormat;

/* Ponto de entrada da caneta — definido em core/ para uso compartilhado
 * (a spec o mostra em brush_engine.h; aqui evita definição duplicada).
 * Valores conforme spec §3.2.A. */
typedef struct StrokePoint {
    float x;          /* coordenada em pixels do canvas */
    float y;
    float pressure;   /* 0.0f a 1.0f */
    float tilt_x;     /* -1.0f a +1.0f */
    float tilt_y;     /* -1.0f a +1.0f */
    float rotation;   /* radianos (barrel rotation) */
    double timestamp; /* segundos de alta precisão */
} StrokePoint;

#ifdef __cplusplus
}
#endif

#endif /* YARIGAI_CORE_TYPES_H */
