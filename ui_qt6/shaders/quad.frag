#version 450
/* Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
 * Fase 2b: amostra o composto CPU (Document::compositeToRgba8) já em RGBA8.
 * Saída opaca sem blend — o quad cobre o swapchain inteiro. */

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

layout(set = 0, binding = 1) uniform sampler2D u_tex;

void main()
{
    fragColor = texture(u_tex, v_uv);
}
