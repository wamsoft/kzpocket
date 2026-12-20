// kzpocket_sdl: SDL3 で作るデスクトップアプリの土台の小物
//
// - findAppRoot     … data/ (UI のパッケージ・フォント) のあるフォルダを、実行ファイルの場所から上へ探す
// - prefDir         … 設定の置き場所。portable.txt があれば実行ファイルの隣の settings/、無ければ OS の場所
// - preferredLanguage … OS の優先言語 (ja / en)
// - attachParentConsole … Windows の GUI の exe から、親のコンソール (cmd / PowerShell) へ標準出力を繋ぐ
// - openUrlSafe     … http / https / mailto だけを OS に渡す (それ以外はプログラムが起動しうるので渡さない)
// - NativeDialogs   … 開く・保存・フォルダのダイアログ。結果は SDL のユーザーイベントでメインスレッドへ戻す
// - createAppWindow … 窓とレンダラー (主ディスプレイの倍率・最小の大きさ・vsync)。snapshot 用のメモリ上の描画面も
//
// パスはすべて UTF-8。
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

namespace kzpocket::sdl {

/// 実行ファイルの場所とその上 (最大 maxUp 段) から、marker (例 "data/app.pkb") のあるフォルダを探す。無ければ空。
/// 今のフォルダは見ない (関連付けで開くと今のフォルダが文書のフォルダになり、そこに置かれたものを読んでしまう)
std::string findAppRoot(const std::string &marker, int maxUp = 6);

/// 設定の置き場所 (末尾に区切りは付けない)。root に portable.txt があれば root/settings、無ければ
/// SDL_GetPrefPath(org, app)。作れなければ空
std::string prefDir(const std::string &root, const char *org, const char *app);

/// OS の優先言語の先頭が日本語なら "ja"、それ以外は "en"
std::string preferredLanguage();

/// Windows: 標準出力・標準エラーが繋がっていなければ親のコンソールへ繋ぐ (リダイレクト・パイプはそのまま)。
/// エクスプローラーから起動したときは親にコンソールが無いので何もしない。Windows 以外は何もしない
void attachParentConsole();

/// URL のスキーム (小文字。無ければ空)
std::string urlScheme(const std::string &url);
/// http / https / mailto なら OS で開いて true。それ以外は開かずに false
bool openUrlSafe(const std::string &url);

/// ネイティブのダイアログ。SDL のダイアログはコールバックが別スレッドから呼ばれうるので、結果を SDL のユーザー
/// イベントに載せてメインスレッドへ戻す。使い方:
///   NativeDialogs dialogs;                         // SDL_Init の後
///   dialogs.openFile(win, 1, filters, n);          // request は呼び分け用の番号
///   … イベントループで: NativeDialogs::Result r; if (dialogs.take(e, r)) { r.request, r.paths }
class NativeDialogs {
public:
	struct Result {
		int request = 0;
		std::vector<std::string> paths;   ///< 取り消しなら空
	};
	NativeDialogs();
	void openFile(SDL_Window *win, int request, const SDL_DialogFileFilter *filters, int nfilters,
	              const char *defaultLocation = nullptr, bool many = false);
	void saveFile(SDL_Window *win, int request, const SDL_DialogFileFilter *filters, int nfilters,
	              const char *defaultLocation = nullptr);
	void openFolder(SDL_Window *win, int request, const char *defaultLocation = nullptr, bool many = false);
	/// e がダイアログの結果なら取り出して true
	bool take(const SDL_Event &e, Result &out) const;
	Uint32 eventType() const { return eventType_; }

private:
	Uint32 eventType_ = 0;
};

struct AppWindowOptions {
	const char *title = "";
	int width = 1280, height = 800;           ///< 論理の大きさ (ポイント)
	int minWidth = 560, minHeight = 360;
	float forceScale = 0.0f;                  ///< 0 より大きければ主ディスプレイの倍率の代わりに使う
	bool scaleByDisplay = true;               ///< 窓の大きさに主ディスプレイの倍率を掛ける (Windows は窓の座標 = 画素のため)
	bool vsync = true;
	const char *linuxIcon = nullptr;          ///< Linux の窓のアイコン (BMP。Windows は exe の資源、macOS は .app が持つ)
};

struct AppWindow {
	SDL_Window *window = nullptr;
	SDL_Renderer *renderer = nullptr;
	SDL_Surface *surface = nullptr;           ///< snapshot のときの描画面 (窓は無い)
	void destroy();
};

/// 窓とレンダラーを作る (SDL_Init(SDL_INIT_VIDEO) の後)。失敗は std::runtime_error
AppWindow createAppWindow(const AppWindowOptions &opt);
/// 窓を作らず、メモリ上の width × height の面にソフトウェア描画で描く (画面の無い CI でも 3 OS で同じに動く)
AppWindow createSnapshotTarget(int width, int height);
/// snapshot の面を BMP で書き出す (PNG にするのはアプリ側。SDL だけで済むように BMP)
bool saveSnapshotBmp(const AppWindow &w, const std::string &path);

} // namespace kzpocket::sdl
