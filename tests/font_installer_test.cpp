// FontInstaller の確認 (ネットワークは使わない。file: で手元のファイルを取る)
#include <kzpocket/sdl/FontInstaller.h>

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace kzpocket::sdl;
namespace fs = std::filesystem;

static int failed = 0, checks = 0;
#define CHECK(c) (++checks, (c) ? (void)0 : (void)(++failed, std::printf("NG %d: %s\n", __LINE__, #c)))

int main() {
	const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
	const fs::path root = fs::temp_directory_path() / ("kzpocket_font_test_" + std::to_string(stamp));
	fs::create_directories(root);
	const std::string src = (root / "src.bin").generic_string(), dir = (root / "out").generic_string();
	const size_t size = 8u << 20;
	std::ofstream(src, std::ios::binary) << std::string(size, 'f');
	std::string url = src[0] == '/' ? "file://" : "file:///";
	for (const char c : src) url += c == ' ' ? std::string("%20") : std::string(1, c);

	FontAsset asset;
	asset.file = "a.otf";
	asset.url = url;
	asset.sha256 = sha256File(src);
	asset.size = size;
	const std::vector<FontAsset> assets{asset};
	const fs::path dest = root / "out" / "a.otf", part = root / "out" / "a.otf.part";

	FontInstaller f;
	// 始まる前の取り消しも効く。reset() するまで残る
	f.cancel();
	for (int i = 0; i < 2; ++i) {
		const auto r = f.run(assets, dir);
		CHECK(!r.ok && r.cancelled && r.installed == 0 && !fs::exists(dest));
	}

	// 取っている途中の取り消し。途中のファイルは残さない
	f.reset();
	int calls = 0;
	auto r = f.run(assets, dir, [&](uint64_t, uint64_t, const std::string &) { ++calls; f.cancel(); });
	CHECK(calls == 1 && !r.ok && r.cancelled && r.installed == 0);
	CHECK(!fs::exists(dest) && !fs::exists(part));

	// reset() すれば同じものを使い回せる
	f.reset();
	r = f.run(assets, dir);
	CHECK(r.ok && !r.cancelled && r.installed == 1 && r.skipped == 0 && isAssetInstalled(dir, asset));
	r = f.run(assets, dir);
	CHECK(r.ok && r.installed == 0 && r.skipped == 1);

	// 一覧と合わないものは置かない
	asset.file = "b.otf";
	asset.sha256 = std::string(64, '0');
	r = f.run({asset}, dir);
	CHECK(!r.ok && !r.cancelled && !r.error.empty() && !fs::exists(root / "out" / "b.otf"));

	fs::remove_all(root);
	std::printf("%d checks, %d failed\n", checks, failed);
	return failed != 0;
}
