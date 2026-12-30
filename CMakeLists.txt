cmake_minimum_required(VERSION 3.21)
project(remote_desktop VERSION 1.4.0 LANGUAGES C)
include(cmake/RemoteC23.cmake)

add_executable(rd-relay src/relay_main.c)
add_executable(rd-stun src/stun_main.c)
foreach(node rd-relay rd-stun)
    target_compile_definitions(${node} PRIVATE RD_VERSION="${PROJECT_VERSION}")
endforeach()
target_include_directories(rd-relay PRIVATE include)
include(CTest)
if(BUILD_TESTING)
    add_executable(rd_c23_tests tests/test_c23.c src/rd_protocol.c)
    target_include_directories(rd_c23_tests PRIVATE include)
    if(WIN32)
        target_link_libraries(rd_c23_tests PRIVATE ws2_32)
    endif()
    add_test(NAME c23_wire_and_sizes COMMAND rd_c23_tests)
endif()
if(NOT WIN32)
    rd_apply_c23()
    install(TARGETS rd-relay rd-stun RUNTIME DESTINATION bin)
    return()
endif()

enable_language(RC)
set_property(SOURCE res/desktop.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/res/share.inc" "${CMAKE_CURRENT_SOURCE_DIR}/res/desktop.manifest")
target_link_libraries(rd-relay PRIVATE ws2_32)
target_link_libraries(rd-stun PRIVATE ws2_32)
if(MINGW)
    target_link_options(rd-relay PRIVATE -static -static-libgcc)
endif()

# Find mbedTLS
find_package(MbedTLS 3.6 CONFIG REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build portable static dependencies" FORCE)
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(yyjson
    URL https://codeload.github.com/ibireme/yyjson/tar.gz/refs/tags/0.13.0
    URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae)
FetchContent_MakeAvailable(yyjson)
FetchContent_Declare(qr
    URL https://codeload.github.com/nayuki/QR-Code-generator/tar.gz/refs/tags/v1.8.0
    URL_HASH SHA256=2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60)
FetchContent_MakeAvailable(qr)
set(NO_SERVER ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
FetchContent_Declare(juice
    URL https://codeload.github.com/paullouisageneau/libjuice/tar.gz/refs/tags/v1.7.6
    URL_HASH SHA256=eeff67ebd5c163e219d93dc1957ec0c60bf9d9e3df5fcf4e7560fdd71d4db062)
FetchContent_MakeAvailable(juice)
set_target_properties(juice PROPERTIES EXCLUDE_FROM_ALL TRUE)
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
    src/rd_access.c
    src/rd_release.c
    src/rd_catalog.c
    src/rd_health.c
    src/rd_audit.c
    src/rd_accessible.c
    src/rd_scope.c
    src/rd_ocr.c
    src/rd_local.c
    src/rd_dav_win.c
    src/rd_devices.c
    src/rd_device_dialog.c
    src/rd_account.c
    src/rd_updates.c
    src/rd_video.c
    src/rd_direct.c
    src/rd_background.c
    src/rd_otp.c
    ${qr_SOURCE_DIR}/c/qrcodegen.c
    src/rd_protocol.c
    src/rd_session.c
    src/rd_identity.c
    src/rd_exchange.c
    src/rd_file.c
    src/rd_folder.c
    src/rd_board.c
    src/rd_audio.c
    src/rd_record.c
    src/rd_calls.c
    src/rd_approval.c
    src/rd_bridge.c
    src/rd_agent_config.c
    src/rd_agent_dialog.c
    src/rd_ai.c
    src/rd_transport.c
    src/rd_auth.c
    src/rd_router.c
    src/rd_screen.c
    src/rd_input.c
    src/rd_encode.c
    src/rd_ui.c
    src/rd_settings.c
    src/rd_home.c
    src/rd_tabs.c
    src/rd_caption.c
    src/rd_preview.c
    src/rd_design.c
    src/rd_share.c
    src/rd_service.c
)
target_include_directories(rd_core PUBLIC include)
target_include_directories(rd_core PRIVATE ${qr_SOURCE_DIR}/c)
set(RD_DEFAULT_RELAY "" CACHE STRING "One or two ID servers separated by a comma")
if(RD_DEFAULT_RELAY MATCHES ";|^,|,$|,.*,")
    message(FATAL_ERROR "Use one or two comma-separated ID servers")
endif()
string(REPLACE "," ";" relay_addresses "${RD_DEFAULT_RELAY}")
foreach(address IN LISTS relay_addresses)
    if(NOT address MATCHES "^([a-zA-Z0-9.-]+)(:([0-9]+))?$")
        message(FATAL_ERROR "RD_DEFAULT_RELAY must be a hostname with optional TCP port")
    endif()
    string(LENGTH "${CMAKE_MATCH_1}" host_length)
    string(LENGTH "${CMAKE_MATCH_3}" port_length)
    if(host_length GREATER 253 OR port_length GREATER 5 OR
       (port_length AND (CMAKE_MATCH_3 LESS 1 OR CMAKE_MATCH_3 GREATER 65535)))
        message(FATAL_ERROR "Invalid RD_DEFAULT_RELAY host length or port")
    endif()
endforeach()
target_compile_definitions(rd_core PRIVATE RD_DEFAULT_RELAY="${RD_DEFAULT_RELAY}")
set_source_files_properties(src/rd_updates.c src/rd_background.c src/rd_access.c src/rd_design.c src/rd_share.c src/rd_ui.c src/rd_settings.c src/rd_tabs.c src/rd_caption.c src/rd_home.c
    PROPERTIES COMPILE_DEFINITIONS "WINVER=0x0A00;_WIN32_WINNT=0x0A00")
if(TARGET MbedTLS::mbedtls_static AND TARGET libjpeg-turbo::turbojpeg-static)
    target_link_libraries(rd_core PRIVATE MbedTLS::mbedtls_static libjpeg-turbo::turbojpeg-static)
else()
    target_link_libraries(rd_core PRIVATE MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto
        libjpeg-turbo::turbojpeg)
endif()
target_compile_definitions(rd_core PUBLIC RD_VERSION="${PROJECT_VERSION}" RD_VERSION_W=L"${PROJECT_VERSION}")
target_link_libraries(rd_core PRIVATE juice-static mfuuid strmiids winhttp bcrypt comdlg32 iphlpapi winmm avifil32 yyjson)
if(MINGW)
    target_link_options(rd_core INTERFACE -static -static-libgcc)
endif()

# The historical local SDK is independent of the approved network tools.
# Keep it available for source users without linking it into any client.
add_library(rd_legacy_sdk STATIC EXCLUDE_FROM_ALL
    src/rd_ai_tools.c src/rd_nl_parser.c src/rd_screen_analyze.c)
target_link_libraries(rd_legacy_sdk PUBLIC rd_core)
if (Tesseract_FOUND)
    target_link_libraries(rd_legacy_sdk PRIVATE Tesseract::tesseract)
    target_compile_definitions(rd_legacy_sdk PRIVATE HAVE_TESSERACT)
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
    target_link_libraries(rd_core PRIVATE runtimeobject uiautomationcore wtsapi32 uuid ws2_32 user32 crypt32 dxgi d3d11 gdi32 comctl32 uxtheme dwmapi shell32 advapi32 ole32 oleaut32 psapi)
endif()

# Every target linking the approval dialog needs the Common Controls v6 manifest.
function(rd_desktop_app app source)
    add_executable(${app} ${source} res/desktop.rc)
    target_link_libraries(${app} PRIVATE rd_core)
    target_include_directories(${app} PRIVATE res)
    if(MSVC)
        target_link_options(${app} PRIVATE /MANIFEST:NO)
    endif()
endfunction()

add_executable(rd-service WIN32 src/service_main.c res/tool.rc)
target_include_directories(rd-service PRIVATE include res)
target_link_libraries(rd-service PRIVATE advapi32 shell32)
if(MINGW)
    target_link_options(rd-service PRIVATE -static)
endif()
rd_desktop_app(rd-host src/host_main.c)
rd_desktop_app(rd-client src/client_main.c)
if(MINGW)
    target_link_options(rd-client PRIVATE -mwindows)
endif()
add_executable(rd-mcp src/mcp_main.c res/tool.rc)
target_sources(rd-relay PRIVATE res/tool.rc)
target_sources(rd-stun PRIVATE res/tool.rc)
target_include_directories(rd-mcp PRIVATE res)
target_include_directories(rd-relay PRIVATE res)
target_include_directories(rd-stun PRIVATE res)
set_source_files_properties(res/tool.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/desktop.ico")
set_property(SOURCE res/desktop.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/desktop.ico")
target_link_libraries(rd-mcp PRIVATE rd_core yyjson)
target_compile_definitions(rd-mcp PRIVATE RD_VERSION="${PROJECT_VERSION}")

function(rd_windows_version app description)
    configure_file(res/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/${app}-version.rc" @ONLY)
    target_sources(${app} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${app}-version.rc")
endfunction()
rd_windows_version(rd-client "Remote Desktop")
rd_windows_version(rd-host "Remote Desktop Host")
rd_windows_version(rd-relay "Remote Desktop Relay")
rd_windows_version(rd-service "Remote Desktop Service")
rd_windows_version(rd-mcp "Remote Desktop Agent Tools")
rd_windows_version(rd-stun "Remote Desktop STUN")
if (BUILD_TESTING)
    add_executable(rd_tests tests/test_core.c)
    target_link_libraries(rd_tests PRIVATE rd_core)
    add_test(NAME rd_core_tests COMMAND rd_tests)
    add_executable(rd_update_tests tests/test_update.c src/rd_release.c)
    target_include_directories(rd_update_tests BEFORE PRIVATE tests/update-key)
    target_link_libraries(rd_update_tests PRIVATE rd_core)
    add_test(NAME update_policy COMMAND rd_update_tests)
    rd_desktop_app(rd_catalog_tests tests/test_catalog.c)
    add_test(NAME sync_catalog COMMAND rd_catalog_tests)
    rd_desktop_app(rd_device_tests tests/test_devices.c)
    add_test(NAME trusted_devices COMMAND rd_device_tests)
    rd_desktop_app(rd_health_tests tests/test_health.c)
    add_test(NAME relay_health COMMAND rd_health_tests)
    rd_desktop_app(rd_ocr_tests tests/test_ocr.c)
    add_test(NAME windows_ocr COMMAND rd_ocr_tests)
    set_tests_properties(windows_ocr PROPERTIES SKIP_RETURN_CODE 77)
    rd_desktop_app(rd_label_tests tests/test_labels.c)
    add_test(NAME accessible_labels COMMAND rd_label_tests)
    rd_desktop_app(rd_probe_update tests/probe_update.c)
    rd_desktop_app(rd_region_tests tests/test_regions.c)
    add_test(NAME changed_regions COMMAND rd_region_tests)
    rd_desktop_app(rd_video_tests tests/test_video.c)
    add_test(NAME video_roundtrip COMMAND rd_video_tests)
    rd_desktop_app(rd_direct_tests tests/test_direct.c)
    add_test(NAME direct_video COMMAND rd_direct_tests)
    set_tests_properties(direct_video PROPERTIES TIMEOUT 25)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        rd_desktop_app(rd_transfer_tests tests/test_transfer.c)
        add_test(NAME transfer_resume COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_transfer.py" "$<TARGET_FILE:rd_transfer_tests>")
        rd_desktop_app(rd_install_tests tests/test_install.c)
        add_test(NAME portable_upgrade COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_install.py" "$<TARGET_FILE:rd_install_tests>")
        add_test(NAME stun_binding COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_stun.py" "$<TARGET_FILE:rd-stun>")
    endif()
    rd_desktop_app(rd_session_tests tests/test_session.c)
    add_test(NAME session COMMAND rd_session_tests)
    find_program(RD_POWERSHELL NAMES pwsh powershell)
    if(RD_POWERSHELL)
        add_test(NAME agent_interfaces COMMAND "${RD_POWERSHELL}" -NoProfile -NonInteractive
            -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_agents.ps1" -Server "$<TARGET_FILE:rd-mcp>")
        add_test(NAME protection_policy COMMAND "${RD_POWERSHELL}" -NoProfile -NonInteractive
            -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_protection.ps1")
    endif()
    option(RD_TEST_GUI "Run loopback GUI tests on an isolated Windows desktop" OFF)
    if(RD_TEST_GUI)
        rd_desktop_app(rd_dpi_tests tests/test_dpi.c)
        add_test(NAME dpi_rendering COMMAND rd_dpi_tests)
        rd_desktop_app(rd_background_tests tests/test_background.c)
        add_test(NAME background_lifecycle COMMAND rd_background_tests)
        set_tests_properties(background_lifecycle PROPERTIES TIMEOUT 15)
        if(Python3_Interpreter_FOUND)
            rd_desktop_app(rd_update_dialog tests/release_upgrade.c)
            add_dependencies(rd_update_dialog rd-client)
            add_test(NAME update_settings COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_upgrade.py"
                "$<TARGET_FILE:rd_update_dialog>" "$<TARGET_FILE:rd-client>" - settings)
        endif()
        rd_desktop_app(rd-test-host src/host_main.c)
        target_sources(rd-test-host PRIVATE tests/test_surface.c)
        rd_desktop_app(rd_windows_tests tests/test_windows.c)
        if(MINGW)
            find_package(SDL2 QUIET CONFIG)
            if(TARGET SDL2::SDL2)
                target_sources(rd_windows_tests PRIVATE tests/phone_windows.c)
                target_link_libraries(rd_windows_tests PRIVATE SDL2::SDL2)
                target_compile_definitions(rd_windows_tests PRIVATE RD_TEST_PHONE_PEER=1)
            endif()
        endif()
        add_dependencies(rd_windows_tests rd-test-host rd-client rd-host rd-mcp rd-relay)
        add_test(NAME windows_session COMMAND rd_windows_tests)
        set_tests_properties(windows_session PROPERTIES TIMEOUT 180)
    endif()
endif()

rd_apply_c23()
install(TARGETS rd-host rd-client rd-relay rd-mcp rd-service RUNTIME DESTINATION bin COMPONENT desktop)
install(FILES res/rd-server.ini.example DESTINATION bin COMPONENT desktop)
install(FILES deploy/rd-relay.service deploy/rd-stun.service deploy/STUN.md DESTINATION deploy COMPONENT desktop)
install(FILES windows/Setup-RemoteDesktop.ps1 windows/README.md DESTINATION Windows COMPONENT desktop)
install(FILES README.md CHANGELOG.md PUBLISHER.txt DESTINATION . COMPONENT desktop)
install(FILES docs/README-EN.md DESTINATION docs COMPONENT desktop)
install(FILES portable/README.md portable/RemoteDesktop.entitlements portable/CMakeLists.txt DESTINATION portable COMPONENT desktop)
install(FILES res/logo-header.svg res/windows-home.png res/mobile-home.png res/mobile-menu.png res/mobile-access.png
    res/mobile-session.png res/mobile-screens.png res/mobile-keys.png res/windows-updates.png
    res/windows-settings.png res/desktop-security.png res/mobile-updates.png res/windows-access.png res/mobile-request.png DESTINATION res COMPONENT desktop)
install(FILES "${juice_SOURCE_DIR}/LICENSE" DESTINATION licenses/libjuice COMPONENT desktop)
install(FILES "${yyjson_SOURCE_DIR}/LICENSE" DESTINATION licenses/yyjson COMPONENT desktop)
install(FILES "${qr_SOURCE_DIR}/c/qrcodegen.h" DESTINATION licenses/qrcodegen COMPONENT desktop)
if(MINGW)
    get_filename_component(RD_CC_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
    foreach(pkg libjpeg-turbo mbedtls libgcc)
        install(DIRECTORY "${RD_CC_BIN}/../share/licenses/${pkg}" DESTINATION licenses
                COMPONENT desktop OPTIONAL)
    endforeach()
endif()
