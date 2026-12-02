cmake_minimum_required(VERSION 3.24)
project(Suns VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SUNS_BUILD_APP "Build the Qt desktop application" ON)
option(SUNS_BUILD_NETWORK "Build suns-host and enable network play in the desktop app" ${SUNS_BUILD_APP})
option(SUNS_BUILD_TESTS "Build unit tests" ON)

if(SUNS_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src/core)

if(SUNS_BUILD_APP OR SUNS_BUILD_NETWORK)
    set(suns_qt_components Core)
    if(SUNS_BUILD_APP)
        list(APPEND suns_qt_components Widgets)
    endif()
    if(SUNS_BUILD_NETWORK)
        list(APPEND suns_qt_components Network)
    endif()
    find_package(Qt6 6.4 REQUIRED COMPONENTS ${suns_qt_components})
    qt_standard_project_setup()

    add_library(suns_turn_exchange STATIC src/app/save_game.cpp)
    target_include_directories(suns_turn_exchange PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/app)
    target_link_libraries(suns_turn_exchange PUBLIC Qt6::Core Suns::Core)
endif()

if(SUNS_BUILD_NETWORK)
    add_subdirectory(src/network)
endif()

if(SUNS_BUILD_APP)
    add_subdirectory(src/app)
endif()

if(SUNS_BUILD_TESTS)
    add_subdirectory(tests)
endif()
