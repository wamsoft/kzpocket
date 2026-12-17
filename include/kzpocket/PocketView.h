// kzpocket: PocketJS (QuickJS + Rust コア) の UI を、エンジンに依らず動かす共通部
//
// PocketView 1 つが PocketJS のランタイム 1 つ (= UI 1 画面) を持つ。エンジン側がやるのは:
//   - .pkb (PocketJS のバンドル) を読んで渡す
//   - 文字の口 (TextSource) を実装して渡す
//   - 表示: CPU 版なら flush で届く RGBA8888 の矩形を自分の画面 (レイヤ・テクスチャ) へ写す、
//           GPU 版なら kzgpu の関数表を渡し、描画中に DrawGpu を呼ぶ
//   - 毎フレーム入力を SetPointer / SetButtons で渡して Tick を呼ぶ。エンジンとの受け渡しは Post / Receive (JSON 1 行)
// 失敗はすべて std::runtime_error で投げる (Rust コアから呼ばれる口では投げずに失敗の状態を返す)
#pragma once

#include "TextSource.h"
#include <pocket/runtime.h>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct pocket_guest_quickjs;
struct kzgpu_host_api;

namespace kzpocket {

class PocketGpu;

// ログの出し先 (既定は捨てる)。level: 0 = 致命, 1 = 重要, 2 以上 = 通常。PocketJS のホストフックもここへ出す
using LogFunc = void (*)(int level, const char *message);
void SetLogFunc(LogFunc func);
void Log(int level, const char *message);

// ホストの契約 (`pocket host export` が出す pocket_profile.h の pocket_profile から作る)
struct Profile {
	const pocket_profile_facts *facts = nullptr;
	const uint8_t *hash = nullptr;   // 32 byte
	uint32_t tickHz = 60;
	uint32_t width = 0, height = 0;  // 論理画面の大きさ (POCKET_PROFILE_WIDTH / HEIGHT)
};
// pocket_profile.h を include した翻訳単位で: kzpocket::Profile p = KZPOCKET_PROFILE(pocket_profile);
#define KZPOCKET_PROFILE(p) \
	kzpocket::Profile{ (p).facts, (p).profile_hash, (p).tick_hz, POCKET_PROFILE_WIDTH, POCKET_PROFILE_HEIGHT }

class PocketView {
public:
	// CPU 版の出力。flush された矩形ごとに呼ばれる。pixels は RGBA8888 の画面全体 (stride = width * 4)
	using FlushFunc = std::function<void(int x, int y, int w, int h, const uint8_t *pixels, size_t stride)>;

	// flush が空なら CPU のラスタを動かさない (GPU 版だけで描く)。gpu を渡すと最初から GPU 版も使う
	// (使えない表なら投げる)。text と gpu は PocketView より長く生きること
	PocketView(const Profile &profile, TextSource *text, std::vector<uint8_t> package, FlushFunc flush,
		const kzgpu_host_api *gpu = nullptr);
	~PocketView();
	PocketView(const PocketView &) = delete;
	PocketView &operator=(const PocketView &) = delete;

	// ---- 入力 (ポインタは論理 px。buttons は POCKET_BUTTON_* の論理和)
	void SetPointer(float x, float y, bool down);
	// ホイール・トラックパッドのスクロール (論理 px、 次の Tick までの分を足し込む。 y が正で内容の終わり側へ
	// = WheelEvent.deltaY と同じ向き)。 ホスト契約とアプリの features に input.scroll が要る
	void AddScroll(float dx, float dy) { scrollX += dx; scrollY += dy; }
	void SetButtons(uint32_t mask) { buttons = mask; }
	uint32_t Buttons() const { return buttons; }

	// ---- エンジンとの受け渡し ("pocket.overlay" サービス。UI 側は @pocketjs/framework/overlay-host の connectOverlay)
	void Post(const std::string &line);       // UI へ 1 行
	bool Receive(std::string &line);           // UI から 1 行 (無ければ false)

	// 1 フレーム進めて描く。失敗したら false (状態はログへ)
	bool Tick();

	// UI が作った texture (ui.uploadTexture の番号) の矩形を、ホストから上書きする (動画のコマなど)。
	// 番号も、それを描くノードもそのままで、次のフレームから新しい画素で描かれる。
	// pixels は w*h 画素を詰めたもの (その texture の形式。RGBA8888 なら 1 画素 4 byte)。
	// Tick の外 (UI のコールバックの中でないところ) から呼ぶ。古い番号・範囲外・大きさ違いは false
	bool UpdateTexture(int32_t handle, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *pixels,
		size_t length);

	// ---- GPU 版 (kzgpu の 2D メッシュ描画)。最初の Tick より前に有効にする
	static bool GpuUsable(const kzgpu_host_api *api);
	bool EnableGpu(const kzgpu_host_api *api);   // api が使えなければ false
	void DisableGpu();
	PocketGpu *Gpu() const { return gpu.get(); }
	bool CpuRaster() const { return (bool)flush; }
	// 今の描画先へ (x, y) を左上に scale 倍で描く (GPU 版が無ければ false)
	bool DrawGpu(float x, float y, float scale);

	// ---- 透過 (ゲーム画面などに重ねる)。最初の Tick より前に決める
	// 有効にすると背景を塗らない。CPU 版の flush の画素は «前乗算アルファの RGBA» になる
	// (重ねるときは dst × (1 − a) + src)。GPU 版は描画先へそのまま重ねて描く。
	// CPU 版は damage 矩形を黒と白の背景に 1 回ずつ描き、その差からアルファを求める
	// (PocketJS のソフトウェアラスタは書き込み先を不透明として扱うため)。ラスタの手間はおよそ 2 倍
	void SetTransparent(bool on);
	bool Transparent() const { return transparent; }

	uint32_t Width() const { return width; }
	uint32_t Height() const { return height; }

private:
	struct Callbacks;   // PocketJS のランタイムへ渡す C の口 (PocketView.cpp)
	friend struct Callbacks;
	Profile profile;
	TextSource *text;
	std::vector<uint8_t> package;
	FlushFunc flush;
	uint32_t width, height;
	std::vector<uint8_t> pixels;   // RGBA8888 (CPU 版の画面。透過なら前乗算アルファ)
	bool transparent = false;
	std::vector<uint8_t> pixelsWhite;   // 透過の CPU 版で使う、白の背景に描いた写し
	pocket_surface surfaceWhite{};
	std::unique_ptr<PocketGpu> gpu;
	pocket_runtime *runtime = nullptr;
	pocket_guest_quickjs *guest = nullptr;

	uint32_t buttons = 0;
	float pointerX = 0, pointerY = 0;
	bool pointerDown = false, pointerValid = false;
	float scrollX = 0, scrollY = 0;

	bool serviceOpen = false;
	std::deque<std::string> inbox;   // エンジン → UI
	std::deque<std::string> outbox;  // UI → エンジン
	std::string pollResult;          // svcPoll の戻り値 (次の呼び出しまで有効)

	pocket_rect region{};
	pocket_surface surface{};
	uint64_t flushToken = 0;
	std::vector<TextSource::Glyph> glyphs;   // CPU 版の文字描画の作業用

	void Boot();
	void PaintText(const pocket_draw_op *op, uint8_t *surfacePixels, size_t stride, const int clip[4]);
};

} // namespace kzpocket
