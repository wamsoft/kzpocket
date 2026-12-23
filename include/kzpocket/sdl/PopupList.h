// 欄に重ねて出す、選ぶ一覧: 出す場所と大きさ・スクロール・キー操作を決め、見えている行だけを UI へ渡す
//
// 開くのは一度に 1 つなので、これもアプリに 1 つでよい。見た目は ui/popup-list.tsx の PopupList (一覧) と
// Select (押すと開く欄)。押されたことは、そこから popup の命令で届く。
//
//   PopupList popup([&](const std::string &s) { return ui.TextWidth(s); });
//   イベントごと (ほかの処理より先): switch (popup.HandleEvent(e)) { … Chosen なら popup.Value() … }
//   UI の命令 popup: event が open なら popup.Open、pick なら popup.Pick、close なら popup.Close
//   状態: "popup": popup.StateJson()
//
// 開いている間 (IsOpen) は、アプリが描いた所への押下も後ろへ通さない。UI の中の押下は PopupList が遮る。
// 文字列は UTF-8、長さは論理 px。
#pragma once

#include <SDL3/SDL.h>
#include <functional>
#include <string>
#include <vector>

namespace kzpocket::sdl {

class PopupList {
public:
	enum class Result {
		Ignored,   ///< 自分の分ではない
		Handled,   ///< 使った
		Chosen,    ///< 選ばれて閉じた。Name() の欄を Value() にする
		Closed,    ///< 選ばずに閉じた
	};
	struct Item { std::string value, label; };
	struct Box { float x = 0, y = 0, w = 0, h = 0; };
	using Measure = std::function<float(const std::string &utf8)>;

	static constexpr float kRowHeight = 26, kPadding = 4;   ///< 1 行の高さと、上下の余白 (枠を含む)

	explicit PopupList(Measure measure) : measure_(std::move(measure)) {}

	/// 開く。anchor: 押された欄 (下に出し、入りきらず上の方が広ければ上に出す)。bounds: はみ出さない範囲。
	/// value: 今の値 (無くてもよい)。maxRows: 一度に見せる行の数。items が空なら開かない
	bool Open(const std::string &name, std::vector<Item> items, const std::string &value, const Box &anchor,
	          const Box &bounds, int maxRows = 12);
	void Close() { open_ = false; }
	bool IsOpen() const { return open_; }

	/// UI で index の行が押された
	Result Pick(int index);
	/// 開いている間のキー (上下・Home・End・PageUp・PageDown・Enter・Esc・Tab)・文字・ホイールを受ける。
	/// 窓の大きさや倍率が変わったら閉じる (イベントはアプリも使うので Ignored を返す)
	Result HandleEvent(const SDL_Event &e);

	/// 最後に開いた欄の名前と、最後に選ばれた値
	const std::string &Name() const { return name_; }
	const std::string &Value() const { return value_; }

	/// 一覧の状態 (JSON)。開いていなければ null
	std::string StateJson() const;

private:
	void MoveTo(int index);
	void ScrollTo(int top);

	Measure measure_;
	bool open_ = false;
	std::string name_, value_;
	std::vector<Item> items_;
	int current_ = -1, cursor_ = -1;   // 今の値の行 / キーで動かす行
	int top_ = 0, rows_ = 0;           // 一番上に見える行と、見える行の数
	float wheel_ = 0;                  // 1 行に満たないホイールの残り
	Box box_;
};

} // namespace kzpocket::sdl
