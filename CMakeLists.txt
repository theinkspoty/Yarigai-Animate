# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Build root: C11 (core, brush_engine) + C++20 (app_model, ui_qt6), Qt6, Sanitizers, AVX2.
cmake_minimum_required(VERSION 3.20)

project(YarigaiAnimate
    VERSION 0.1.0
    DESCRIPTION "Yarigai — software proprietario de ilustracao e animacao 2D do Estudio Inkspoty"
    LANGUAGES C CXX)

# --- Padrões de linguagem -------------------------------------------------
# C11 (gnu11: extensões de plataforma p/ pthread etc., sem sair do padrão C11)
# C++20 estrito para app_model/ e ui_qt6/.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# --- Opções de build ------------------------------------------------------
option(YARIGAI_ENABLE_SANITIZERS "Ativar ASan + UBSan (LeakSanitizer incluso no Linux)" OFF)
option(YARIGAI_WERROR            "Tratar warnings como erros" OFF)
option(YARIGAI_NATIVE_ARCH       "Compilar com -march=native (habilita AVX2 onde disponível)" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerWarningsAndSanitizers)

find_package(Threads REQUIRED)
include(CTest) # habilita BUILD_TESTING (padrão ON) e o `ctest`

# --- Módulos ---------------------------------------------------------------
# Camada 1: núcleo imutável (C11)
add_subdirectory(core)

# Camada 2: engine de brush proprietária (Fase 1)
add_subdirectory(brush_engine)

# Camada 3: modelo de aplicação (Fase 2)
add_subdirectory(app_model)

# Camada 4: interface Qt6 (Fase 2 — requer Qt6Widgets)
option(YARIGAI_BUILD_UI "Construir o executável yarigai (Qt6 Widgets)" ON)
if(YARIGAI_BUILD_UI)
    # GuiPrivate: headers <rhi/qrhi.h> do QRhi; ShaderTools: qsb (Fase 2b).
    find_package(Qt6 REQUIRED COMPONENTS Widgets GuiPrivate ShaderTools)
    add_subdirectory(ui_qt6)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

# Identidade do produto no build (usado pelo diálogo Sobre / metadados)
set(YARIGAI_STUDIO_NAME "Inkspoty")
set(YARIGAI_PRODUCT_NAME "Yarigai")
