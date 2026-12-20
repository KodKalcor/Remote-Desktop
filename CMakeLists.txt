cmake_minimum_required(VERSION 3.20)
project(remote_desktop C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(rd_core
    src/rd_protocol.c
    src/rd_ai.c
)
target_include_directories(rd_core PUBLIC include)

if (WIN32)
    target_link_libraries(rd_core PRIVATE ws2_32 user32)
endif()

add_executable(rd-host src/host_main.c)
target_link_libraries(rd-host PRIVATE rd_core)

add_executable(rd-client src/client_main.c)
target_link_libraries(rd-client PRIVATE rd_core)

install(TARGETS rd-host rd-client RUNTIME DESTINATION bin)
