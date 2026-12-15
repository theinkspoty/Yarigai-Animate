# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Camada 1: núcleo imutável (C11 puro, ABI estável).

add_library(yarigai_core STATIC
    src/tile_memory.c
    src/telemetry.c
)

target_include_directories(yarigai_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(yarigai_core PRIVATE Threads::Threads)

# Comentário de propriedade embutido no binário (identidade do produto).
target_compile_definitions(yarigai_core PRIVATE
    YARIGAI_STUDIO_NAME="Inkspoty"
    YARIGAI_PRODUCT_NAME="Yarigai"
)
