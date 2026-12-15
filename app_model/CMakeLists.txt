# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Camada 3: modelo de aplicação (C++20, STL pura — sem Qt).

add_library(yarigai_model STATIC
    src/document.cpp
    src/xsheet_timeline.cpp
    src/light_table.cpp
    src/fill_tool.cpp
)

target_include_directories(yarigai_model PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Dependências de camada: app_model → brush_engine/core (nunca o inverso).
target_link_libraries(yarigai_model PUBLIC yarigai_brush yarigai_core)

target_compile_definitions(yarigai_model PRIVATE
    YARIGAI_STUDIO_NAME="Inkspoty"
    YARIGAI_PRODUCT_NAME="Yarigai"
)
