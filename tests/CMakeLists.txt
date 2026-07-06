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

add_executable(test_ir_dispatch test_ir_dispatch.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_dispatch PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_dispatch COMMAND test_ir_dispatch)

add_executable(test_ir_frame test_ir_frame.c ${SRC}/ir/ir_frame.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_frame PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_frame COMMAND test_ir_frame)

add_executable(test_ir_tx_pack test_ir_tx_pack.c ${SRC}/ir/ir_tx_pack.c)
target_include_directories(test_ir_tx_pack PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_tx_pack COMMAND test_ir_tx_pack)

add_executable(test_ir_file test_ir_file.c ${SRC}/db/ir_file.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_file PRIVATE ${SRC}/ir ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_file COMMAND test_ir_file)

add_executable(test_db_sort test_db_sort.c ${SRC}/db/db_sort.c)
target_include_directories(test_db_sort PRIVATE ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME db_sort COMMAND test_db_sort)

add_executable(test_settings test_settings.c ${SRC}/app/settings.c)
target_include_directories(test_settings PRIVATE ${SRC} ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME settings COMMAND test_settings)

add_executable(test_ir_resolve test_ir_resolve.c ${SRC}/db/ir_resolve.c
    ${SRC}/ir/ir_encode.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_resolve PRIVATE ${SRC}/ir ${SRC}/db ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_resolve COMMAND test_ir_resolve)

add_executable(test_ir_trace test_ir_trace.c ${SRC}/ui/ir_trace.c)
target_include_directories(test_ir_trace PRIVATE ${SRC}/ui ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_trace COMMAND test_ir_trace)

add_executable(test_remote_model test_remote_model.c ${SRC}/remote/remote_model.c
    ${SRC}/db/ir_file.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_remote_model PRIVATE ${SRC}/remote ${SRC}/db ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME remote_model COMMAND test_remote_model)

add_executable(test_ir_golden test_ir_golden.c ${SRC}/ir/ir_decode.c ${SRC}/ir/ir_protocols.c)
target_include_directories(test_ir_golden PRIVATE ${SRC}/ir ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME ir_golden COMMAND test_ir_golden)
