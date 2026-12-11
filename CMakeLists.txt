# SPDX-FileCopyrightText: 2026 BOYZ0221
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.24)
project(GPUExecutionLab VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
add_executable(gpu-lab src/main.cpp)
target_compile_features(gpu-lab PRIVATE cxx_std_20)
if(WIN32)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
        find_package(Git REQUIRED)
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE LAB_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
        execute_process(COMMAND "${GIT_EXECUTABLE}" --no-optional-locks status --porcelain
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE LAB_GIT_STATUS OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
        set(LAB_SOURCE_STATE committed)
        if(LAB_GIT_STATUS)
            set(LAB_SOURCE_STATE dirty_at_configure)
        endif()
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE_REVISION")
        file(READ "${CMAKE_CURRENT_SOURCE_DIR}/SOURCE_REVISION" LAB_COMMIT LIMIT 128)
        string(STRIP "${LAB_COMMIT}" LAB_COMMIT)
        set(LAB_SOURCE_STATE archive_revision)
    else()
        message(FATAL_ERROR "Use a Git checkout or an exported source archive containing SOURCE_REVISION.")
    endif()
    string(LENGTH "${LAB_COMMIT}" LAB_COMMIT_LENGTH)
    if(NOT LAB_COMMIT MATCHES "^[0-9a-f]+$" OR LAB_COMMIT MATCHES "^0+$" OR
       (NOT LAB_COMMIT_LENGTH EQUAL 40 AND NOT LAB_COMMIT_LENGTH EQUAL 64))
        message(FATAL_ERROR "Invalid source revision.")
    endif()
    target_sources(gpu-lab PRIVATE src/capabilities/windows.cpp src/core/lab.cpp
        benchmarks/etw/etw.cpp benchmarks/memory/memory.cpp benchmarks/pipeline/pipeline.cpp)
    target_include_directories(gpu-lab PRIVATE src/core)
    set(LAB_SDK "$ENV{WindowsSDKVersion}")
    string(REGEX REPLACE "[/\\\\]+$" "" LAB_SDK "${LAB_SDK}")
    if(NOT LAB_SDK)
        set(LAB_SDK "${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}")
    endif()
    target_compile_definitions(gpu-lab PRIVATE LAB_COMMIT="${LAB_COMMIT}"
        LAB_VERSION="${PROJECT_VERSION}"
        LAB_SOURCE_STATE="${LAB_SOURCE_STATE}"
        LAB_HOST_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
        LAB_SDK="${LAB_SDK}")
    target_link_libraries(gpu-lab PRIVATE d3d12 dxgi dxguid d3dcompiler advapi32 user32 gdi32 tdh)
endif()
if(MSVC)
    target_compile_options(gpu-lab PRIVATE /W4 /utf-8)
endif()
if(BUILD_TESTING)
    add_test(NAME cli_help COMMAND gpu-lab --help)
    add_test(NAME cli_reject_unknown COMMAND gpu-lab invalid)
    set_tests_properties(cli_reject_unknown PROPERTIES WILL_FAIL TRUE)
    add_test(NAME cli_info COMMAND gpu-lab info)
    set_tests_properties(cli_info PROPERTIES TIMEOUT 15 SKIP_RETURN_CODE 77)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    add_test(NAME data_contract COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_evidence.py")
    set_tests_properties(data_contract PROPERTIES TIMEOUT 15 ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    if(WIN32)
        add_test(NAME memory_checksum COMMAND gpu-lab --memory-cpu-test)
        add_test(NAME etw_pairing COMMAND gpu-lab --etw-cpu-test)
        add_test(NAME cli_status COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_lab02.py" "$<TARGET_FILE:gpu-lab>")
        set_tests_properties(cli_status PROPERTIES TIMEOUT 30 ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
    endif()
endif()
