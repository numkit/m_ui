cmake_minimum_required(VERSION 3.21)
project(numkit_m_ui VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NUMKIT_BUILD_TESTS "Build GoogleTest suite" ON)

if(NOT TARGET numkit_engine OR NOT TARGET numkit_graphics OR NOT TARGET numkit_table)
    include(FetchContent)
    foreach(_mui_dep engine graphics table m_lang math str)
        if(NOT TARGET numkit_${_mui_dep})
            if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../${_mui_dep}/CMakeLists.txt")
                set(NUMKIT_BUILD_CLI OFF CACHE BOOL "" FORCE)
                add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../${_mui_dep}" _deps/numkit_${_mui_dep})
            else()
                FetchContent_Declare(
                    numkit_${_mui_dep}
                    GIT_REPOSITORY https://github.com/numkit/${_mui_dep}.git
                    GIT_TAG main
                )
                FetchContent_MakeAvailable(numkit_${_mui_dep})
            endif()
        endif()
    endforeach()
endif()

if(NOT TARGET keel::json)
    include(FetchContent)
    find_package(keel_json QUIET CONFIG)
    if(TARGET keel::keel_json AND NOT TARGET keel::json)
        add_library(keel::json ALIAS keel::keel_json)
    endif()
    if(NOT TARGET keel::json)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../keelcpp/json/CMakeLists.txt")
            add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../keelcpp/json" _deps/keel_json)
        else()
            FetchContent_Declare(keel_json GIT_REPOSITORY https://github.com/keelcpp/json.git GIT_TAG 6e52149a99f781b4402e33e67f67eee41b92b21b)
            FetchContent_MakeAvailable(keel_json)
        endif()
    endif()
endif()

set(_NUMKIT_M_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "modules/m_ui root dir")

add_library(numkit_m_ui STATIC
    src/module.cpp
    src/containers.cpp
    src/controls.cpp
    src/data_menus_dialogs.cpp
    src/events.cpp
    src/events_dispatch.cpp
    src/html_file_dialogs.cpp
)
add_library(numkit::m_ui ALIAS numkit_m_ui)

target_include_directories(numkit_m_ui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(numkit_m_ui
    PUBLIC
        numkit_engine
        numkit_graphics
    PRIVATE
        numkit_table
        keel::keel
        keel::json
)

if(COMMAND keel_enforce_guidelines AND NOT TARGET numkit_m_ui_keel_guidelines)
    keel_enforce_guidelines(numkit_m_ui
        SCOPE ALL
        BAN_STL ON
        BAN_RAW_INTS ALL
        BAN_RAW_FLOATS ALL
        BAN_ARITHMETIC_STATIC_CAST ALL
        BAN_VOID_CAST ALL
        ALLOW_STDEXCEPT OFF
        ALLOW_STDEXCEPT_IN_HEADERS OFF
        HEADERS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include"
        ALLOWED_ANGLE_PREFIXES "numkit/" "keel/"
        WARNINGS OFF
    )
endif()

function(numkit_m_ui_enable_tests)
    if(NOT NUMKIT_BUILD_TESTS OR EMSCRIPTEN)
        return()
    endif()
    if(NOT TARGET GTest::gtest_main)
        return()
    endif()
    if(NOT TARGET numkit_m_ui_test)
        add_executable(numkit_m_ui_test "${_NUMKIT_M_UI_ROOT}/tests/cpp_api_test.cpp")
        target_link_libraries(numkit_m_ui_test PRIVATE
            numkit_m_ui
            numkit_m_lang
            numkit_math
            numkit_table
            numkit_str
            GTest::gtest_main
        )
        if(TARGET numkit_m_ui_guikit)
            target_link_libraries(numkit_m_ui_test PRIVATE numkit_m_ui_guikit)
            target_compile_definitions(numkit_m_ui_test PRIVATE NUMKIT_M_UI_HAS_GUIKIT=1)
        endif()
        if(MSVC)
            target_link_options(numkit_m_ui_test PRIVATE /STACK:8388608)
        endif()
        add_test(NAME numkit_m_ui_test COMMAND numkit_m_ui_test)
    endif()
endfunction()
