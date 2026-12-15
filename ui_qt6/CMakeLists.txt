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
    Qt6::GuiPrivate      # <rhi/qrhi.h> — QRhiWidget (Fase 2b)
    Qt6::ShaderTools     # qsb em tempo de build
    yarigai_model
    yarigai_brush
    yarigai_core
)

# Shaders do viewport (Fase 2b-1): só SPIR-V — o backend é Vulkan.
# Alias gerado: ":/shaders/quad.vert.qsb" (PREFIX "/", path mantido).
qt6_add_shaders(yarigai "yarigai_shaders"
    NOGLSL NOHLSL NOMSL
    PREFIX "/"
    FILES
        shaders/quad.vert
        shaders/quad.frag
)

# Identidade do produto embutida no binário (diálogo Sobre, metadados).
target_compile_definitions(yarigai PRIVATE
    YARIGAI_STUDIO_NAME="Inkspoty"
    YARIGAI_PRODUCT_NAME="Yarigai"
    YARIGAI_VERSION="${PROJECT_VERSION}"
)
