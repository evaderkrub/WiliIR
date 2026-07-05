cmake_minimum_required(VERSION 3.13)
project(wiliir_tests C)
set(CMAKE_C_STANDARD 11)
enable_testing()
set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_executable(test_ir_nec test_ir_nec.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_nec PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_nec COMMAND test_ir_nec)

add_executable(test_ir_pd test_ir_pd.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_pd PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_pd COMMAND test_ir_pd)

add_executable(test_ir_manchester test_ir_manchester.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_manchester PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_manchester COMMAND test_ir_manchester)

add_executable(test_ir_kaseikyo test_ir_kaseikyo.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_kaseikyo PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_kaseikyo COMMAND test_ir_kaseikyo)
