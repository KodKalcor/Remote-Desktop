# Only targets owned by this directory use the project language contract.
# FetchContent dependencies live in subdirectories and select their own dialect.
include(CheckCSourceCompiles)
function(rd_check_c23)
    set(CMAKE_C_STANDARD 23)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(CMAKE_C_EXTENSIONS OFF)
    set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
    check_c_source_compiles([=[
        #if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L
        #error C23 required
        #endif
        static_assert(true);
        [[nodiscard]] static bool ready(const void *p) { return p != nullptr; }
        int check(void) { int x[2] = {}; return ready(x) && !x[1]; }
    ]=] RD_COMPILER_HAS_C23)
    if(NOT RD_COMPILER_HAS_C23)
        message(FATAL_ERROR
            "Remote Desktop requires ISO C23 (__STDC_VERSION__ >= 202311L). "
            "Select a C23 compiler such as GCC 15+ or Clang 18+ in a fresh build directory.")
    endif()
    message(STATUS "Remote Desktop: ISO C23, ${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}")
endfunction()

rd_check_c23()

function(rd_apply_c23)
    get_property(rd_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(rd_target IN LISTS rd_targets)
        get_target_property(rd_kind "${rd_target}" TYPE)
        if(rd_kind MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|OBJECT_LIBRARY|MODULE_LIBRARY)$")
            set_target_properties("${rd_target}" PROPERTIES
                C_STANDARD 23 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
            # Expose the POSIX and desktop APIs used by the Linux client in ISO mode.
            if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_compile_definitions("${rd_target}" PRIVATE _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
            elseif(APPLE)
                target_compile_definitions("${rd_target}" PRIVATE _DARWIN_C_SOURCE)
            endif()
        endif()
    endforeach()
endfunction()
