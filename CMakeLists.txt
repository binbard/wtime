cmake_minimum_required(VERSION 3.25)
project(wtime VERSION 0.1.0 LANGUAGES C)

if(NOT WIN32)
    message(FATAL_ERROR "wtime requires Windows")
endif()

option(WTIME_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

function(wtime_configure_target target)
    target_compile_features(${target} PRIVATE c_std_11)
    set_target_properties(${target} PROPERTIES C_EXTENSIONS OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
        set_target_properties(${target} PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        if(WTIME_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        if(WTIME_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
        if(MINGW)
            target_link_options(${target} PRIVATE -municode -static-libgcc)
        endif()
    endif()
endfunction()

add_executable(wtime wtime.c)
wtime_configure_target(wtime)
target_compile_definitions(wtime PRIVATE WTIME_VERSION="${PROJECT_VERSION}")
target_link_libraries(wtime PRIVATE psapi)

include(CTest)
if(BUILD_TESTING)
    find_program(WTIME_PWSH NAMES pwsh REQUIRED)
    add_executable(wtime_probe tests/probe.c)
    wtime_configure_target(wtime_probe)
    foreach(test_case IN ITEMS help version usage missing exit arguments streams metrics)
        add_test(NAME cli.${test_case}
            COMMAND "${WTIME_PWSH}" -NoLogo -NoProfile -File
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.ps1"
                -Wtime "$<TARGET_FILE:wtime>"
                -Probe "$<TARGET_FILE:wtime_probe>"
                -Case "${test_case}" -Version "${PROJECT_VERSION}")
        set_tests_properties(cli.${test_case} PROPERTIES TIMEOUT 45)
    endforeach()
endif()

install(TARGETS wtime RUNTIME DESTINATION bin)
install(FILES README.md LICENSE CHANGELOG.md DESTINATION share/wtime)

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME wtime)
set(CPACK_PACKAGE_VENDOR "binbard")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Low-overhead Windows command benchmark")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/binbard/wtime")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(WTIME_PACKAGE_ARCH x64)
else()
    set(WTIME_PACKAGE_ARCH x86)
endif()
set(CPACK_PACKAGE_FILE_NAME
    "wtime-${PROJECT_VERSION}-windows-${WTIME_PACKAGE_ARCH}-${CMAKE_C_COMPILER_ID}")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")
set(CPACK_PACKAGE_CHECKSUM SHA256)
include(CPack)
