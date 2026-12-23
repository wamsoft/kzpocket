// kzpocket_sdl: 共有フォントフォルダへフォントを入れる
//
// 同じフォントを使う複数のアプリが 1 組だけ持てるように、ユーザーごとの共有フォントフォルダ
// (Windows %LOCALAPPDATA%\wamsoft\fonts、macOS ~/Library/Application Support/wamsoft/fonts、
//  Linux $XDG_DATA_HOME/wamsoft/fonts) へ、一覧 (fonts.json) のファイルを取ってきて置く。
//
// - 取得は OS の curl (Windows 10 以降・macOS・主な Linux に入っている) を子プロセスで動かし、標準出力を受ける
//   (アプリに TLS のライブラリを持たせない)。https と file (試験用) だけ
// - 受けながら SHA-256 を計算し、一覧の値と大きさが合ったときだけ .part から名前を変えて置く
// - 置いてあるファイルが一覧と合っていれば取り直さない
// - run() は時間がかかるので作業スレッドで呼ぶ。cancel() はどのスレッドからでもよい
//
// パスはすべて UTF-8。
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct SDL_Process;

namespace kzpocket::sdl {

/// 一覧の 1 ファイル
struct FontAsset {
	std::string file;      ///< 置き場所からの相対パス ("NotoSansJP-Regular.otf"、"licenses/OFL.txt")
	std::string url;
	std::string sha256;    ///< 小文字 16 進 64 字
	uint64_t size = 0;
	std::string family;    ///< フォントなら family 名 (表示用。ライセンス文書は空)
	std::string group;     ///< まとまりの名前 (sans / serif など。アプリが入れるものを選ぶ)
};

/// fonts.json を読む: {"files": [{"file", "url", "sha256", "size", "family"?, "group"?}, …]}。
/// 形が違う・file が置き場所の外を指す ("..", 絶対パス) なら false と err
bool parseFontManifest(const std::string &json, std::vector<FontAsset> &out, std::string &err);

/// 置き場所に一覧どおりのファイルがあるか (大きさと SHA-256)
bool isAssetInstalled(const std::string &dir, const FontAsset &a);

/// SHA-256 (小文字 16 進)。ファイルが読めなければ空
std::string sha256File(const std::string &path);
std::string sha256Hex(const void *data, size_t len);

class FontInstaller {
public:
	struct Result {
		bool ok = false;
		bool cancelled = false;
		std::string error;     ///< 失敗の説明 (日本語)
		int installed = 0;     ///< 取ってきて置いた数
		int skipped = 0;       ///< もう置いてあった数
	};
	/// done / total はバイト (置いてあるものは数えない)、file は今のファイル
	using ProgressFn = std::function<void(uint64_t done, uint64_t total, const std::string &file)>;

	/// assets を dir へ入れる (作業スレッドで。dir は無ければ作る)
	Result run(const std::vector<FontAsset> &assets, const std::string &dir, const ProgressFn &progress = {});
	/// 取り消す (どのスレッドからでも。取得中の curl も止める)。run() が始まる前でも効き、reset() するまで残る
	void cancel();
	/// 取り消しをなかったことにする。使い回すときに、作業スレッドを始める前に呼ぶ (run() の最中は不可)
	void reset() { cancel_ = false; }

	/// 使う curl (見つからなければ空)
	static std::string curlPath();

private:
	bool fetch(const FontAsset &a, const std::string &dest, uint64_t base, uint64_t total, const ProgressFn &progress,
	           std::string &err);

	std::atomic<bool> cancel_{false};
	std::mutex mutex_;
	SDL_Process *proc_ = nullptr;
};

} // namespace kzpocket::sdl
