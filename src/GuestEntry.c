/* PocketJS の C ゲスト (SDK の guest.c) を作るときの入口。guest.c を、次の 2 つを足して読む
 *
 * 1. JS のスタックの上限を、動かしているスレッドのスタックに合わせる。QuickJS の既定は 1 MB で、Windows の主スレッドの
 *    既定の大きさと同じなので、入れ子の深い画面では JS の例外になる前にプロセスが何も言わずに落ちる。逆に、
 *    スタックを大きくしても既定のままでは使われない
 *
 * 2. 32 bit の MSVC では、構造体を 8 byte 境界に揃えて渡す。Rust のランタイムは、揃っていない pocket_op_arg /
 *    pocket_result を「不正な引数」として断るが、32 bit の MSVC はスタックを 4 byte 境界にしか揃えないので、guest.c の
 *    ローカル変数をそのまま渡すと、呼び出しの深さしだいで失敗する */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* pthread_getattr_np */
#endif
#include <pocket/runtime.h>
#include <quickjs.h>
#include <stdint.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <pthread.h>
#endif

/* 今の場所からスタックの端までの残り。分からない環境では 0 */
static size_t kzpocket_stack_left(void) {
	char here;
	uintptr_t low = 0, now = (uintptr_t)&here;
#if defined(_WIN32) && _WIN32_WINNT >= 0x0602
	ULONG_PTR lo = 0, hi = 0;
	GetCurrentThreadStackLimits(&lo, &hi);
	low = (uintptr_t)lo;
#elif defined(__linux__)
	pthread_attr_t attr;
	void *addr = NULL;
	size_t size = 0;
	if (pthread_getattr_np(pthread_self(), &attr) == 0) {
		if (pthread_attr_getstack(&attr, &addr, &size) == 0) low = (uintptr_t)addr;
		pthread_attr_destroy(&attr);
	}
#elif defined(__APPLE__)
	low = (uintptr_t)pthread_get_stackaddr_np(pthread_self()) - pthread_get_stacksize_np(pthread_self());
#endif
	return low && now > low ? (size_t)(now - low) : 0;
}

static JSRuntime *kzpocket_new_runtime(void) {
	const size_t KEEP = 64 * 1024;        /* JS から呼ぶ側 (Rust・文字の計測) の分。JS の上限では守られない。
	                                          大きくすると、既定の 1 MB のままのアプリで使える深さが減る */
	const size_t MOST = 8 * 1024 * 1024;   /* スタックに上限の無い環境でも、終わらない再帰を止める */
	JSRuntime *rt = JS_NewRuntime();
	size_t left = kzpocket_stack_left();
	if (rt && left) {
		size_t size = left > 2 * KEEP ? left - KEEP : left / 2;
		JS_SetMaxStackSize(rt, size < MOST ? size : MOST);
	}
	return rt;
}
#define JS_NewRuntime kzpocket_new_runtime

#if defined(_MSC_VER) && defined(_M_IX86)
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
#endif

#include "guest.c"
