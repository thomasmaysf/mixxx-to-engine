cmake_minimum_required(VERSION 3.16)
project(mixxx-to-engine
        VERSION 1.0.0
        DESCRIPTION "Export a Mixxx library to Engine DJ without copying audio"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(SQLite3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "Build libdjinterop examples" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static libraries" FORCE)
FetchContent_Declare(
    libdjinterop
    GIT_REPOSITORY https://github.com/xsco/libdjinterop.git
    GIT_TAG d61727c5a3369f79d11b70afba6c925ddeb7f54c
)
FetchContent_MakeAvailable(libdjinterop)

add_library(mixxx_to_engine_lib
    src/cli.cpp
    src/sqlite_util.cpp
    src/protobuf_lite.cpp
    src/beats.cpp
    src/waveform.cpp
    src/path_mapper.cpp
    src/progress.cpp
    src/mixxx_reader.cpp
    src/engine_writer.cpp
    src/export_job.cpp
)
target_include_directories(mixxx_to_engine_lib PUBLIC src)
target_link_libraries(mixxx_to_engine_lib
    PUBLIC
        DjInterop
        SQLite::SQLite3
        ZLIB::ZLIB
        Threads::Threads
)
target_compile_options(mixxx_to_engine_lib PRIVATE -Wall -Wextra -Wpedantic)

add_executable(mixxx-to-engine src/main.cpp)
target_link_libraries(mixxx-to-engine PRIVATE mixxx_to_engine_lib)

install(TARGETS mixxx-to-engine RUNTIME DESTINATION bin)

enable_testing()
add_subdirectory(tests)
