cmake_minimum_required(VERSION 3.22)
project(JavaPackLoader LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

add_library(JavaPackLoader SHARED
    src/main.cpp
    src/core/Arm64Hook.cpp
    src/core/Config.cpp
    src/core/CrashGuard.cpp
    src/atlas/RenderAtlasResolver.cpp
    src/vfs/JavaPackVFS.cpp
    src/layers/TranslationPipeline.cpp
    src/loader/PackLoader.cpp
    src/ui/InGameMenu.cpp
)

target_include_directories(JavaPackLoader PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(JavaPackLoader PRIVATE
    nlohmann_json::nlohmann_json
)

if(ANDROID)
    target_compile_options(JavaPackLoader PRIVATE
        -fPIC -O2 -ffunction-sections -fdata-sections -fexceptions -fno-rtti -w
    )
    target_link_options(JavaPackLoader PRIVATE
        -Wl,--gc-sections -Wl,--hash-style=gnu -Wl,-z,max-page-size=16384
    )
    target_link_libraries(JavaPackLoader PRIVATE
        android log z EGL GLESv3 GLESv2
    )
endif()
