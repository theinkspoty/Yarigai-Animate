# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Camada 2: engine de brush proprietária (C11 + SIMD, zero dependências).

add_library(yarigai_brush STATIC
    src/brush_engine.c
    src/stroke_math.c
    src/pixel_blender.c
    src/simd_kernels.c
)

target_include_directories(yarigai_brush PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Paridade bit-a-bit entre os caminhas escalar e AVX2 exige IEEE-754 strict:
# sem contracção FMA (o GCC usa -ffp-contract=fast por padrão).
target_compile_options(yarigai_brush PRIVATE -ffp-contract=off)

# Depende só do core/ pelos tipos compartilhados (StrokePoint, tipos de pixel).
target_link_libraries(yarigai_brush PUBLIC yarigai_core)

# sqrtf/floorf do <math.h> exigem -lm nos executáveis finais (lib estática
# não embute a dependência; propagamos via PUBLIC).
if(NOT MSVC)
    target_link_libraries(yarigai_brush PUBLIC m)
endif()

target_compile_definitions(yarigai_brush PRIVATE
    YARIGAI_STUDIO_NAME="Inkspoty"
    YARIGAI_PRODUCT_NAME="Yarigai"
)
