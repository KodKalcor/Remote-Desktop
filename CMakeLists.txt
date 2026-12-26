cmake_minimum_required(VERSION 3.20)
project(remote_desktop VERSION 0.1.0 LANGUAGES C RC)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Find mbedTLS
find_package(MbedTLS 3.6 CONFIG REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:/utf-8>)
endif()

# Find Tesseract (optional)
find_package(Tesseract QUIET)

# Find x264 (optional)
find_package(x264 QUIET)

# Find FFmpeg (optional)
find_package(FFmpeg QUIET)

add_library(rd_core
    src/rd_protocol.c
    src/rd_session.c
    src/rd_exchange.c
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
if(TARGET MbedTLS::mbedtls_static AND TARGET libjpeg-turbo::turbojpeg-static)
    target_link_libraries(rd_core PRIVATE MbedTLS::mbedtls_static libjpeg-turbo::turbojpeg-static)
else()
    target_link_libraries(rd_core PRIVATE MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto
        libjpeg-turbo::turbojpeg)
endif()
target_link_libraries(rd_core PRIVATE bcrypt comdlg32 iphlpapi)
if(MINGW)
    target_link_options(rd_core INTERFACE -static -static-libgcc)
endif()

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

add_executable(rd-host src/host_main.c res/desktop.rc)
target_link_libraries(rd-host PRIVATE rd_core)

add_executable(rd-client src/client_main.c res/desktop.rc)
target_link_libraries(rd-client PRIVATE rd_core)
add_executable(rd-relay src/relay_main.c)
target_link_libraries(rd-relay PRIVATE rd_core)
foreach(app rd-client rd-host)
    target_include_directories(${app} PRIVATE res)
    if(MSVC)
        target_link_options(${app} PRIVATE /MANIFEST:NO)
    endif()
endforeach()

include(CTest)
if (BUILD_TESTING)
    add_executable(rd_tests tests/test_core.c)
    target_link_libraries(rd_tests PRIVATE rd_core)
    add_test(NAME rd_core_tests COMMAND rd_tests)
    add_executable(rd_session_tests tests/test_session.c)
    target_link_libraries(rd_session_tests PRIVATE rd_core)
    add_test(NAME session COMMAND rd_session_tests)
    option(RD_TEST_GUI "Run local interactive Windows desktop tests" OFF)
    if(RD_TEST_GUI)
        add_executable(rd_windows_tests tests/test_windows.c)
        target_link_libraries(rd_windows_tests PRIVATE rd_core)
        add_test(NAME windows_session COMMAND rd_windows_tests)
        set_tests_properties(windows_session PROPERTIES TIMEOUT 55)
    endif()
endif()

install(TARGETS rd-host rd-client rd-relay RUNTIME DESTINATION bin)
