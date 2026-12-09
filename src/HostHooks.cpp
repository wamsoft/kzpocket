// PocketJS アーカイブが要求するホストフック 6 個 (リンクする実行ファイル/DLL ごとに 1 組)
// ログ・パニックは kzpocket::SetLogFunc で決めた出し先へ出す
#include "kzpocket/PocketView.h"

#include <cstdlib>
#include <cstring>
#include <string>
#ifdef _WIN32
#include <malloc.h>
#endif

extern "C" {

#ifdef _WIN32
void *pocket_host_alloc(size_t size, size_t align) {
	if (align < sizeof(void *)) align = sizeof(void *);
	return _aligned_malloc(size ? size : 1, align);
}

void pocket_host_free(void *pointer, size_t, size_t) {
	if (pointer) _aligned_free(pointer);
}

void *pocket_host_realloc(void *pointer, size_t, size_t align, size_t new_size) {
	if (align < sizeof(void *)) align = sizeof(void *);
	return _aligned_realloc(pointer, new_size ? new_size : 1, align);
}
#else
// aligned_alloc はサイズが align の倍数である必要がある
static size_t PocketRoundUp(size_t size, size_t align) { return (size + align - 1) / align * align; }

void *pocket_host_alloc(size_t size, size_t align) {
	if (align < sizeof(void *)) align = sizeof(void *);
	return aligned_alloc(align, PocketRoundUp(size ? size : 1, align));
}

void pocket_host_free(void *pointer, size_t, size_t) {
	free(pointer);
}

void *pocket_host_realloc(void *pointer, size_t old_size, size_t align, size_t new_size) {
	void *grown = pocket_host_alloc(new_size, align);
	if (grown && pointer) {
		memcpy(grown, pointer, old_size < new_size ? old_size : new_size);
		free(pointer);
	}
	return grown;
}
#endif

void pocket_host_panic(const char *message, size_t length) {
	std::string text = "kzpocket: panic: " + std::string(message, length);
	kzpocket::Log(0, text.c_str());
	std::abort();
}

void pocket_host_log(int32_t level, const char *message, size_t length) {
	std::string text = "kzpocket: " + std::string(message, length);
	kzpocket::Log(level <= 1 ? 1 : 2, text.c_str());
}

void pocket_host_boot_stage(int32_t) {}

} // extern "C"
