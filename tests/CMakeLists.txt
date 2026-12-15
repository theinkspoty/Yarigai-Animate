# Yarigai — Desenvolvido pelo Estúdio Inkspoty. Propriedade do Estúdio Inkspoty.
# Suíte de testes (CTest).

add_executable(test_tile_memory core_tests/test_tile_memory.c)
target_link_libraries(test_tile_memory PRIVATE yarigai_core Threads::Threads)
add_test(NAME core.tile_memory COMMAND test_tile_memory)

# Teste visual/numérico da brush engine sobre o core (saídas .pam)
add_executable(test_brush_stroke brush_golden_tests/test_brush_stroke.c)
target_link_libraries(test_brush_stroke PRIVATE yarigai_brush yarigai_core Threads::Threads)
add_test(NAME brush.stroke COMMAND test_brush_stroke)

# Histórico Copy-on-Write do app_model (spec §3.4 + §4.1)
add_executable(test_undo_stack undo_tests/test_undo_stack.cpp)
target_link_libraries(test_undo_stack PRIVATE yarigai_model)
add_test(NAME model.undo_stack COMMAND test_undo_stack)

# X-Sheet vertical + Cel Bank do app_model (spec §3.3.A, §3.4.D)
add_executable(test_xsheet xsheet_tests/test_xsheet.cpp)
target_link_libraries(test_xsheet PRIVATE yarigai_model)
add_test(NAME model.xsheet COMMAND test_xsheet)

# Light Table / Onion Skin do app_model (spec §3.3.B)
add_executable(test_light_table light_table_tests/test_light_table.cpp)
target_link_libraries(test_light_table PRIVATE yarigai_model)
add_test(NAME model.light_table COMMAND test_light_table)

# Balde de tinta com Gap Closing (spec §2 linha 209)
add_executable(test_fill_tool fill_tool_tests/test_fill_tool.cpp)
target_link_libraries(test_fill_tool PRIVATE yarigai_model)
add_test(NAME model.fill_tool COMMAND test_fill_tool)
