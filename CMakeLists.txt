cmake_minimum_required(VERSION 3.19)

# kzpocket: PocketJS (TSX/Solid の UI を QuickJS + Rust コアで動かす) をエンジンに依らず組み込む共通部
#
# add_subdirectory で使う。作るターゲット:
#   kzpocket          … 共通部 (PocketView / PocketGpu / ホストフック)。これをリンクすれば全部入る
#   kzpocket_guest    … PocketJS の C ゲスト + Rust の静的アーカイブ
#   kzpocket_quickjs  … QuickJS-NG (KZPOCKET_QUICKJS_TARGET を指定したときは作らない)
#   kzpocket_glyphware … glyphware で文字を扱う TextSource (glyphware のターゲットがあるとき)
#   kzpocket_dialog   … 定義から組み立てる入力画面・メニューと、小さな設定画面の部品 (KZPOCKET_BUILD_DIALOG)
#   kzpocket_sdl      … SDL3 のデスクトップアプリの土台 (kzpocket_glyphware と SDL3 があるとき。KZPOCKET_BUILD_SDL)
#
# 変数:
#   KZPOCKET_SDK_DIR           手元にある PocketJS C SDK (include/pocket, lib/<triple>/, src/guest-quickjs/)。空なら下の方法で用意する
#   KZPOCKET_SDK_SOURCE        AUTO (既定。作成済みがあれば取り、無ければ作る) / BUILD (ソースから作る) / PREBUILT (作成済みを取る)。cmake/PocketSdk.cmake
#   KZPOCKET_SDK_TRIPLE        SDK の環境。空ならコンパイラから決める。知らない環境ではここに渡す
#                              (作り方は KZPOCKET_SDK_TOOLCHAIN・_CARGO_ARGS・_RUSTFLAGS・_ENV。cmake/PocketSdkBuild.cmake)
#   KZPOCKET_AUTO_SDK          OFF なら SDK を作らず取りもせず、すでにあるものが見つからないときはエラーにする
#   POCKETJS_DIR               SDK を作るときの PocketJS のソース (無ければ GitHub の KZPOCKET_POCKETJS_REV)
#   KZPOCKET_KZGPU_INCLUDE_DIR kzgpu の純 C ヘッダー (kzgpu_host_api.h / kzgpu_mesh2d.h) の場所。
#                              空なら third_party/kzgpu の写しを使う
#   KZPOCKET_QUICKJS_TARGET    既にある QuickJS-NG のターゲットを使うとき、その名前 (エンジン自身が QuickJS-NG を
#                              リンクしていて二重定義になる場合)。PocketJS が検証している版は 0.16.2

add_compile_options("$<$<AND:$<C_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:C>>:/utf-8>")
add_compile_options("$<$<AND:$<CXX_COMPILER_ID:MSVC>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")

project(kzpocket C CXX)
# 親が 17 より新しい規格を指定していればそれに従う
if (NOT CMAKE_CXX_STANDARD OR CMAKE_CXX_STANDARD LESS 17)
	set(CMAKE_CXX_STANDARD 17)
endif ()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(KZPOCKET_SDK_DIR "" CACHE PATH "Existing PocketJS C SDK directory (empty: see KZPOCKET_SDK_SOURCE)")
set(KZPOCKET_KZGPU_INCLUDE_DIR "" CACHE PATH "kzgpu pure C headers (empty: bundled copy)")
set(KZPOCKET_QUICKJS_TARGET "" CACHE STRING "Existing QuickJS-NG target to use instead of the bundled one")
include(cmake/PocketSdk.cmake)   # KZPOCKET_SDK_RESOLVED を決める

# --- QuickJS-NG (PocketJS のゲストが使う JS エンジン)
if (KZPOCKET_QUICKJS_TARGET)
	set(_KZP_QJS_TARGET ${KZPOCKET_QUICKJS_TARGET})
else ()
	set(_QJS ${CMAKE_CURRENT_SOURCE_DIR}/external/quickjs-ng)
	add_library(kzpocket_quickjs STATIC
		${_QJS}/quickjs.c ${_QJS}/dtoa.c ${_QJS}/libregexp.c ${_QJS}/libunicode.c)
	target_include_directories(kzpocket_quickjs PUBLIC ${_QJS})
	set_property(TARGET kzpocket_quickjs PROPERTY C_STANDARD 11)
	set_property(TARGET kzpocket_quickjs PROPERTY POSITION_INDEPENDENT_CODE ON)
	if (MSVC)
		target_compile_options(kzpocket_quickjs PRIVATE /experimental:c11atomics /wd4018 /wd4244 /wd4267 /wd4996 /wd4146)
		target_compile_definitions(kzpocket_quickjs PRIVATE _CRT_SECURE_NO_WARNINGS)
	else ()
		target_compile_definitions(kzpocket_quickjs PRIVATE _GNU_SOURCE)
		target_compile_options(kzpocket_quickjs PRIVATE -w)
	endif ()
	set(_KZP_QJS_TARGET kzpocket_quickjs)
endif ()

# --- PocketJS ランタイム (Rust の静的アーカイブ) と C ゲスト
file(GLOB _POCKET_LIB "${KZPOCKET_SDK_RESOLVED}/lib/*/pocket_runtime.lib" "${KZPOCKET_SDK_RESOLVED}/lib/*/libpocket_runtime.a")
if (NOT _POCKET_LIB)
	message(FATAL_ERROR "kzpocket: PocketJS SDK not found in ${KZPOCKET_SDK_RESOLVED}")
endif ()
add_library(kzpocket_guest STATIC src/GuestEntry.c)   # 中で SDK の guest.c を読む
target_include_directories(kzpocket_guest PUBLIC
	${KZPOCKET_SDK_RESOLVED}/include ${KZPOCKET_SDK_RESOLVED}/include/pocket ${KZPOCKET_SDK_RESOLVED}/src/guest-quickjs)
set_property(TARGET kzpocket_guest PROPERTY C_STANDARD 11)
set_property(TARGET kzpocket_guest PROPERTY POSITION_INDEPENDENT_CODE ON)
# Rust の no_std アーカイブは compiler_builtins の C ライブラリ名 (memcpy / strlen / wcslen / sin など) を
# 弱シンボルで持っている。実行ファイルへ静的にリンクすると共有ライブラリの libc より先にこちらが選ばれ、全体が
# これを使ってしまう。特に wcslen は Rust 側が wchar_t = 4 byte 前提なので、wchar_t が 2 byte の機種では
# 文字列の長さがすべて狂う (家庭用ゲーム機で、ログが途中で切れ起動時に例外になった)。MSVC 以外では
# これらの名前をアーカイブの中で局所化し、Rust 側もシステムの libc を使うようにする
if (NOT MSVC AND NOT EMSCRIPTEN)   # wasm の objcopy は記号を変えられない
	set(_POCKET_OBJCOPY "${CMAKE_OBJCOPY}")
	if (NOT _POCKET_OBJCOPY)
		get_filename_component(_CC_DIR "${CMAKE_C_COMPILER}" DIRECTORY)
		find_program(_POCKET_OBJCOPY NAMES llvm-objcopy objcopy HINTS "${_CC_DIR}")
	endif ()
	if (_POCKET_OBJCOPY)
		set(_POCKET_LIBC_NAMES
			memcpy memmove memset memcmp bcmp strlen wcslen acos acosf acosh acoshf asin
			asinf asinh asinhf atan atan2 atan2f atanf cbrt cbrtf ceil ceilf copysign
			copysignf cos cosf cosh coshf erf erfc erfcf erff exp exp2 exp2f
			expf expm1 expm1f fabs fabsf fdim fdimf floor floorf fma fmaf fmax
			fmaxf fmin fminf fmod fmodf hypot hypotf ilogb ilogbf ldexp ldexpf log
			log10 log10f log1p log1pf log2 log2f logf pow powf rint rintf round
			roundf scalbn scalbnf sin sinf sinh sinhf sqrt sqrtf tan tanf tanh
			tanhf tgamma tgammaf trunc truncf
		)
		set(_POCKET_LOCALIZE_FILE "${CMAKE_CURRENT_BINARY_DIR}/pocket_localize_symbols.txt")
		string(REPLACE ";" "\n" _POCKET_LIBC_LINES "${_POCKET_LIBC_NAMES}")
		file(WRITE "${_POCKET_LOCALIZE_FILE}" "${_POCKET_LIBC_LINES}\n")
		set(_POCKET_LIB_LOCAL "${CMAKE_CURRENT_BINARY_DIR}/libpocket_runtime_local.a")
		add_custom_command(OUTPUT "${_POCKET_LIB_LOCAL}"
			COMMAND "${_POCKET_OBJCOPY}" "--localize-symbols=${_POCKET_LOCALIZE_FILE}" "${_POCKET_LIB}" "${_POCKET_LIB_LOCAL}"
			DEPENDS "${_POCKET_LIB}" "${_POCKET_LOCALIZE_FILE}"
			COMMENT "kzpocket: localizing libc names in the PocketJS runtime archive")
		add_custom_target(kzpocket_runtime_local DEPENDS "${_POCKET_LIB_LOCAL}")
		add_dependencies(kzpocket_guest kzpocket_runtime_local)
		set(_POCKET_LIB "${_POCKET_LIB_LOCAL}")
	else ()
		message(WARNING "kzpocket: objcopy not found; libc names in the PocketJS archive stay global")
	endif ()
endif ()
# アーカイブは IMPORTED のターゲットにして、 リンクの並びの循環 (下の kzpocket) に加われるようにする
add_library(kzpocket_runtime_archive STATIC IMPORTED GLOBAL)
set_target_properties(kzpocket_runtime_archive PROPERTIES IMPORTED_LOCATION "${_POCKET_LIB}")
target_link_libraries(kzpocket_guest PUBLIC ${_KZP_QJS_TARGET} kzpocket_runtime_archive)
if (MSVC)
	target_compile_options(kzpocket_guest PRIVATE /experimental:c11atomics)
endif ()
if (WIN32)
	# Rust (no_std) アーカイブが参照する Windows のシステムライブラリ
	target_link_libraries(kzpocket_guest PUBLIC ntdll userenv ws2_32 bcrypt)
endif ()
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
	# QuickJS とゲストがスレッドの関数を使う。glibc 2.33 までは libc と別のライブラリ
	target_link_libraries(kzpocket_guest PUBLIC pthread)
	if (TARGET kzpocket_quickjs)
		target_link_libraries(kzpocket_quickjs PUBLIC pthread)
	endif ()
endif ()

# --- 共通部
add_library(kzpocket STATIC
	src/PocketView.cpp src/PocketGpu.cpp src/ShapedTextSource.cpp src/HostHooks.cpp)
target_include_directories(kzpocket PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if (KZPOCKET_KZGPU_INCLUDE_DIR)
	target_include_directories(kzpocket PUBLIC ${KZPOCKET_KZGPU_INCLUDE_DIR})
else ()
	target_include_directories(kzpocket PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/kzgpu)
endif ()
set_property(TARGET kzpocket PROPERTY POSITION_INDEPENDENT_CODE ON)
if (MSVC)
	# PocketJS の ABI ヘッダーは __cplusplus で C++11 以上かを見る (MSVC は既定で 199711 を返す)
	target_compile_options(kzpocket PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
endif ()
target_link_libraries(kzpocket PUBLIC kzpocket_guest)
# PocketJS のランタイム (アーカイブ) は確保・パニックの口 (pocket_host_alloc / free / panic、 HostHooks.cpp) を
# 呼ぶので、 アーカイブの後ろにもう一度 kzpocket が並ぶようにする (静的ライブラリの循環。 GNU ld は
# 並び順に 1 回しか見ないため、 これが無いと Linux で未定義参照になる)
set_property(TARGET kzpocket_runtime_archive APPEND PROPERTY INTERFACE_LINK_LIBRARIES kzpocket)

option(KZPOCKET_BUILD_TESTS "Build kzpocket's tests" OFF)
if (KZPOCKET_BUILD_TESTS)
	enable_testing()
endif ()

# --- 定義から組み立てる入力画面 (kzpocket/dialog/。docs/ダイアログの使い方.md)
#   画面のデータは dialog_ui/data/userconf.pkb。読んでバイト列で渡すのは呼ぶ側
option(KZPOCKET_BUILD_DIALOG "Build kzpocket_dialog (input screens built from a definition)" OFF)
if (KZPOCKET_BUILD_DIALOG)
	add_library(kzpocket_dialog STATIC src/dialog/Screen.cpp src/dialog/Value.cpp src/dialog/Dialog.cpp src/dialog/Overlay.cpp src/dialog/Menu.cpp)
	set_property(TARGET kzpocket_dialog PROPERTY POSITION_INDEPENDENT_CODE ON)
	target_link_libraries(kzpocket_dialog PUBLIC kzpocket)
	if (KZPOCKET_BUILD_TESTS)
		add_executable(kzpocket_dialog_test tests/dialog_test.cpp)
		target_link_libraries(kzpocket_dialog_test PRIVATE kzpocket_dialog)
		target_compile_definitions(kzpocket_dialog_test PRIVATE DIALOG_PKB="${CMAKE_CURRENT_SOURCE_DIR}/dialog_ui/data/userconf.pkb")
		if (MSVC)
			target_link_options(kzpocket_dialog_test PRIVATE /STACK:8388608)   # QuickJS を主スレッドで動かす
		endif ()
		add_test(NAME kzpocket_dialog COMMAND kzpocket_dialog_test)
		add_executable(kzpocket_menu_test tests/menu_test.cpp)
		target_link_libraries(kzpocket_menu_test PRIVATE kzpocket_dialog)
		target_compile_definitions(kzpocket_menu_test PRIVATE DIALOG_PKB="${CMAKE_CURRENT_SOURCE_DIR}/dialog_ui/data/userconf.pkb")
		if (MSVC)
			target_link_options(kzpocket_menu_test PRIVATE /STACK:8388608)
		endif ()
		add_test(NAME kzpocket_menu COMMAND kzpocket_menu_test)
	endif ()
endif ()

# --- glyphware で文字を扱う TextSource (glyphware のターゲットがあるときだけ)
#   親で add_subdirectory(glyphware) してから kzpocket を取り込むか、KZPOCKET_GLYPHWARE_DIR を渡す
set(KZPOCKET_GLYPHWARE_DIR "" CACHE PATH "glyphware source directory (optional, for kzpocket_glyphware)")
if (NOT TARGET glyphware AND KZPOCKET_GLYPHWARE_DIR)
	set(GLYPHWARE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
	set(GLYPHWARE_INSTALL OFF CACHE BOOL "" FORCE)
	add_subdirectory(${KZPOCKET_GLYPHWARE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/glyphware)
endif ()
if (TARGET glyphware)
	add_library(kzpocket_glyphware STATIC src/GlyphwareTextSource.cpp)
	set_property(TARGET kzpocket_glyphware PROPERTY POSITION_INDEPENDENT_CODE ON)
	target_link_libraries(kzpocket_glyphware PUBLIC kzpocket glyphware)
endif ()

# --- SDL3 で作るデスクトップアプリの土台 (kzpocket_glyphware と SDL3 があるときだけ)
#   SdlUiLayer (UI を SDL_Renderer の上で動かす)・SdlMesh2D (kzgpu の 2D メッシュを SDL_Renderer で)・
#   AppSupport (データの根・設定の場所・言語・コンソール・URL・ダイアログ・窓)・
#   FontInstaller (共有フォントフォルダへ fonts.json のフォントを curl で入れる)・
#   LineProcess (子プロセスと 1 行ずつやりとりする)・PopupList (欄に重ねて出す、選ぶ一覧)・TableView (行と列のある表)
option(KZPOCKET_BUILD_SDL "Build kzpocket_sdl when SDL3 is available" ON)
if (KZPOCKET_BUILD_SDL AND TARGET kzpocket_glyphware)
	if (NOT TARGET SDL3::SDL3)
		find_package(SDL3 CONFIG QUIET)
	endif ()
	if (TARGET SDL3::SDL3)
		add_library(kzpocket_sdl STATIC src/sdl/SdlUiLayer.cpp src/sdl/SdlMesh2D.cpp src/sdl/AppSupport.cpp
			src/sdl/FontInstaller.cpp src/sdl/LineEdit.cpp src/sdl/TextFieldInput.cpp src/sdl/LineProcess.cpp
			src/sdl/PopupList.cpp src/sdl/TableView.cpp)
		set_property(TARGET kzpocket_sdl PROPERTY POSITION_INDEPENDENT_CODE ON)
		target_link_libraries(kzpocket_sdl PUBLIC kzpocket_glyphware SDL3::SDL3)
		if (MSVC)
			# 画面の入れ子が深いと JS がスタックを多く使う。Windows の既定は 1 MB なので、macOS / Linux と同じ 8 MB にする
			target_link_options(kzpocket_sdl INTERFACE /STACK:8388608)
		endif ()
		if (KZPOCKET_BUILD_TESTS)
			add_executable(kzpocket_line_edit_test tests/line_edit_test.cpp)
			target_link_libraries(kzpocket_line_edit_test PRIVATE kzpocket_sdl)
			add_test(NAME kzpocket_line_edit COMMAND kzpocket_line_edit_test)
			add_executable(kzpocket_line_process_test tests/line_process_test.cpp)
			target_link_libraries(kzpocket_line_process_test PRIVATE kzpocket_sdl)
			add_test(NAME kzpocket_line_process COMMAND kzpocket_line_process_test)
			add_executable(kzpocket_font_installer_test tests/font_installer_test.cpp)
			target_link_libraries(kzpocket_font_installer_test PRIVATE kzpocket_sdl)
			add_test(NAME kzpocket_font_installer COMMAND kzpocket_font_installer_test)
			add_executable(kzpocket_popup_list_test tests/popup_list_test.cpp)
			target_link_libraries(kzpocket_popup_list_test PRIVATE kzpocket_sdl)
			add_test(NAME kzpocket_popup_list COMMAND kzpocket_popup_list_test)
			add_executable(kzpocket_table_view_test tests/table_view_test.cpp)
			target_link_libraries(kzpocket_table_view_test PRIVATE kzpocket_sdl)
			add_test(NAME kzpocket_table_view COMMAND kzpocket_table_view_test)
		endif ()
	endif ()
endif ()
