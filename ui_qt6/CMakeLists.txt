# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Camada 4: interface Qt6 → executável "yarigai".

set(CMAKE_AUTOMOC ON)

add_executable(yarigai WIN32 MACOSX_BUNDLE
    src/main.cpp
    src/viewport/canvas_widget.cpp
    src/xsheet/xsheet_widget.cpp
)

target_include_directories(yarigai PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(yarigai PRIVATE
    Qt6::Widgets
    yarigai_model
    yarigai_brush
    yarigai_core
)

# Identidade do produto embutida no binário (diálogo Sobre, metadados).
target_compile_definitions(yarigai PRIVATE
    YARIGAI_STUDIO_NAME="Inkspoty"
    YARIGAI_PRODUCT_NAME="Yarigai"
    YARIGAI_VERSION="${PROJECT_VERSION}"
)
