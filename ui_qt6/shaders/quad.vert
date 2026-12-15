#version 450
/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
 * Fase 2b: triângulo full-screen gerado por gl_VertexIndex (sem vertex buffer).
 * O uniform de 48 B carrega escala/deslocamento — pan/zoom do viewport vira
 * atualização de uniform, sem recriar pipeline nem re-upload de textura. */

layout(location = 0) out vec2 v_uv;

layout(set = 0, binding = 0) uniform Ubo {
    vec4 scale;  /* xy = escala, zw = folga */
    vec4 offset; /* xy = deslocamento em UV */
    vec4 pad;    /* alinhamento std140: 48 bytes no total */
} u;

void main()
{
    const vec2 pos[3] = vec2[](vec2(-1.0, -1.0),
                               vec2( 3.0, -1.0),
                               vec2(-1.0,  3.0));
    const vec2 p = pos[gl_VertexIndex];

    /* Espaço de recorte y-up → UV com v=0 no topo (primeira linha do QImage). */
    v_uv = vec2((p.x * 0.5 + 0.5) * u.scale.x + u.offset.x,
                (0.5 - p.y * 0.5) * u.scale.y + u.offset.y);

    gl_Position = vec4(p, 0.0, 1.0);
}
