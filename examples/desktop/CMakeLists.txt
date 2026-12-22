cmake_minimum_required(VERSION 3.24)

# kzpocket_sdl で作るデスクトップアプリの見本 (docs/アプリの作り方.md)
# 先に kzpocket の tools/build_ui.sh を動かす (data/kzhello.pkb と host/export/pocket_profile.h ができる)

if(NOT CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "vcpkg toolchain")
endif()
project(kzhello VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>")
    # vcpkg の x64-windows-static と CRT をそろえる
    if(VCPKG_TARGET_TRIPLET MATCHES "-static$")
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# 自分のアプリへ写したら、ここを自分のリポジトリから見た場所に直す
set(KZPOCKET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "kzpocket")
set(GLYPHWARE_DIR "${KZPOCKET_DIR}/../glyphware" CACHE PATH "glyphware (無ければ GitHub から取る)")

# glyphware を先に入れる (このターゲットがあると kzpocket_glyphware が、SDL3 もあれば kzpocket_sdl ができる)
set(GLYPHWARE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLYPHWARE_INSTALL OFF CACHE BOOL "" FORCE)
if(EXISTS "${GLYPHWARE_DIR}/CMakeLists.txt")
    add_subdirectory("${GLYPHWARE_DIR}" "${CMAKE_BINARY_DIR}/_local/glyphware")
else()
    include(FetchContent)
    FetchContent_Declare(glyphware GIT_REPOSITORY https://github.com/wamsoft/glyphware.git
        GIT_TAG 21dc2afc96cc399959b3e3bf525729a40aa92e6e)
    FetchContent_MakeAvailable(glyphware)
endif()
find_package(SDL3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
add_subdirectory("${KZPOCKET_DIR}" "${CMAKE_BINARY_DIR}/_local/kzpocket")   # PocketJS の SDK も用意する

# WIN32: コンソール窓を出さない。標準出力は main.cpp の attachParentConsole で親へ繋ぐ
add_executable(kzhello WIN32 src/main.cpp)
target_include_directories(kzhello PRIVATE host/export)
target_link_libraries(kzhello PRIVATE kzpocket_sdl nlohmann_json::nlohmann_json)
