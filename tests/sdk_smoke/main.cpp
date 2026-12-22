// SDK の Rust の部分を呼んで戻ってくるか。設定が無いので作れず、NULL が返る
#include <cstdio>
#include "pocket/pocket_runtime.h"

int main() {
	pocket_runtime *runtime = pocket_runtime_create(nullptr);
	std::printf("pocket_runtime_create(nullptr) = %p\n", static_cast<void *>(runtime));
	pocket_runtime_destroy(runtime);
	return runtime ? 1 : 0;
}
