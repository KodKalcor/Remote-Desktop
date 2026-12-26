cmake_minimum_required(VERSION 3.20)
project(remote_desktop VERSION 0.0.2 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Find mbedTLS
find_package(mbedTLS REQUIRED)

# Find Tesseract (optional)
find_package(Tesseract QUIET)

# Find x264 (optional)
find_package(x264 QUIET)

# Find FFmpeg (optional)
find_package(FFmpeg QUIET)

add_library(rd_core
    src/rd_protocol.c
    src/rd_ai.c
    src/rd_transport.c
    src/rd_auth.c
    src/rd_router.c
    src/rd_screen.c
    src/rd_input.c
    src/rd_encode.c
    src/rd_ui.c
    src/rd_ai_tools.c
    src/rd_nl_parser.c
    src/rd_service.c
    src/rd_screen_analyze.c
)
target_include_directories(rd_core PUBLIC include)
target_link_libraries(rd_core PRIVATE MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)

if (Tesseract_FOUND)
    target_link_libraries(rd_core PRIVATE Tesseract::tesseract)
    target_compile_definitions(rd_core PRIVATE HAVE_TESSERACT)
endif()

if (x264_FOUND)
    target_link_libraries(rd_core PRIVATE x264::x264)
    target_compile_definitions(rd_core PRIVATE HAVE_X264)
endif()

if (FFmpeg_FOUND)
    target_link_libraries(rd_core PRIVATE FFmpeg::avcodec FFmpeg::avutil FFmpeg::swscale)
    target_compile_definitions(rd_core PRIVATE HAVE_FFMPEG)
endif()

if (WIN32)
    target_link_libraries(rd_core PRIVATE ws2_32 user32 crypt32 dxgi d3d11 gdi32 comctl32 uxtheme dwmapi shell32 advapi32 ole32 oleaut32 psapi)
endif()

add_executable(rd-host src/host_main.c)
target_link_libraries(rd-host PRIVATE rd_core)

add_executable(rd-client src/client_main.c)
target_link_libraries(rd-client PRIVATE rd_core)

include(CTest)
if (BUILD_TESTING)
    add_executable(rd_tests tests/test_core.c)
    target_link_libraries(rd_tests PRIVATE rd_core)
    add_test(NAME rd_core_tests COMMAND rd_tests)
endif()

install(TARGETS rd-host rd-client RUNTIME DESTINATION bin)