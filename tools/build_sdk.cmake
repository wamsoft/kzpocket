# PocketJS の C SDK を作る (bun と cargo が要る)。configure のときと同じ作り方・同じ置き場
#
# 使い方:
#   cmake -DKZPOCKET_SDK_TRIPLE=<triple か ターゲット定義の .json> [-D...] -P tools/build_sdk.cmake
#
#   -DOUT=<フォルダ>                 SDK をここへも写す (まだ無いフォルダ)
#   -DPOCKETJS_DIR=<checkout>        既定は kzpocket の隣の pocketjs。無ければ GitHub から KZPOCKET_POCKETJS_REV を取る
#   -DKZPOCKET_SDK_TOOLCHAIN=nightly-2026-07-02
#   "-DKZPOCKET_SDK_CARGO_ARGS=-Zbuild-std=core,alloc;-Zjson-target-spec"
#   "-DKZPOCKET_SDK_RUSTFLAGS=..."  "-DKZPOCKET_SDK_ENV=NAME=VALUE;..."  -DKZPOCKET_SDK_CACHE_DIR=<置き場>
#
# 最後の行に SDK の場所を標準出力へ出す
cmake_minimum_required(VERSION 3.19)
get_filename_component(_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if (NOT KZPOCKET_SDK_TRIPLE)
	message(FATAL_ERROR "usage: cmake -DKZPOCKET_SDK_TRIPLE=<triple or target.json> [-DOUT=<dir>] -P tools/build_sdk.cmake")
endif ()
if (NOT DEFINED POCKETJS_DIR)
	set(POCKETJS_DIR "${_root}/../pocketjs")
endif ()
get_filename_component(_cwd "." ABSOLUTE BASE_DIR "${CMAKE_BINARY_DIR}")
foreach (_v POCKETJS_DIR OUT KZPOCKET_SDK_CACHE_DIR)
	if (${_v})
		get_filename_component(${_v} "${${_v}}" ABSOLUTE BASE_DIR "${_cwd}")
	endif ()
endforeach ()
if (KZPOCKET_SDK_TRIPLE MATCHES "\\.json$")
	get_filename_component(KZPOCKET_SDK_TRIPLE "${KZPOCKET_SDK_TRIPLE}" ABSOLUTE BASE_DIR "${_cwd}")
endif ()
if (OUT AND EXISTS "${OUT}")
	message(FATAL_ERROR "${OUT} already exists")
endif ()
include("${_root}/cmake/PocketSdkBuild.cmake")

_kzpocket_find_tools(_tools)
if (NOT _tools)
	message(FATAL_ERROR "bun and cargo (Rust) are needed")
endif ()
_kzpocket_cache_dir(_cache)
if (NOT _cache)
	message(FATAL_ERROR "cannot write the SDK cache; pass -DKZPOCKET_SDK_CACHE_DIR=<dir>")
endif ()
_kzpocket_sdk_from_source("${KZPOCKET_SDK_TRIPLE}" "${_cache}/unversioned" TRUE _sdk _how)
message(STATUS "kzpocket: PocketJS SDK: ${_sdk} (${_how})")
if (OUT)
	file(COPY "${_sdk}/" DESTINATION "${OUT}")
	set(_sdk "${OUT}")
endif ()
execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${_sdk}")
