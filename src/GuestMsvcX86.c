/* 32 bit の MSVC で PocketJS の C ゲスト (SDK の guest.c) を作るときの入口
 *
 * Rust のランタイムは、8 byte 境界に無い pocket_op_arg / pocket_result を「不正な引数」として断る。
 * 32 bit の MSVC はスタックを 4 byte 境界にしか揃えないので、guest.c のローカル変数をそのまま渡すと、呼び出しの
 * 深さしだいで失敗する。境界を指定した写しを通して渡す */
#include <pocket/runtime.h>
#include <string.h>

static int32_t kzpocket_runtime_op(pocket_runtime *runtime, uint16_t op, const void *args, size_t length, pocket_result *out) {
	__declspec(align(8)) pocket_op_arg aligned[6];
	__declspec(align(8)) pocket_result result;
	int32_t status;
	if (length > sizeof(aligned)) return POCKET_STATUS_INVALID;
	if (length) memcpy(aligned, args, length);
	result = *out;
	status = pocket_runtime_op(runtime, op, aligned, length, &result);
	*out = result;
	return status;
}

#define pocket_runtime_op kzpocket_runtime_op
#include "guest.c"
