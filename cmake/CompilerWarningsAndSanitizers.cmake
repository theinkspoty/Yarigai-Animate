# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Warnings rigorosos + perfis de sanitização (ASan/LSan/UBSan) + -march=native.

include(CheckCCompilerFlag)

# --- Warnings --------------------------------------------------------------
if(MSVC)
    add_compile_options(/W4)
    if(YARIGAI_WERROR)
        add_compile_options(/WX)
    endif()
else()
    add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wpointer-arith
        -Wcast-qual
        $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>
        $<$<COMPILE_LANGUAGE:C>:-Wmissing-prototypes>
        $<$<COMPILE_LANGUAGE:C>:-Wold-style-definition>
    )
    if(YARIGAI_WERROR)
        add_compile_options(-Werror)
    endif()
endif()

# --- Sanitizers (ASan + UBSan; LeakSanitizer vem junto com ASan no Linux) --
if(YARIGAI_ENABLE_SANITIZERS AND NOT MSVC)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

# --- Arquitetura nativa (AVX2 etc.) ---------------------------------------
if(YARIGAI_NATIVE_ARCH AND NOT MSVC)
    check_c_compiler_flag("-march=native" YARIGAI_HAS_MARCH_NATIVE)
    if(YARIGAI_HAS_MARCH_NATIVE)
        add_compile_options(-march=native)
    endif()
endif()
