// 1 行の文字の欄の入力: SDL のキー・文字・IME・貼り付けを受けて LineEdit を動かし、UI が描く位置を決める
//
// 欄がいくつあっても、入力を受けるのは 1 つなので、これもアプリに 1 つでよい。ほかの欄の文字はアプリが持つ。
// 見た目は ui/text-field.tsx の TextField。押した所と欄の場所は、そこから field の命令で届く。
//
//   SdlUiLayer ui(…);
//   TextFieldInput field(window, [&](const std::string &s) { return ui.TextWidth(s); });
//   イベントごと: switch (field.HandleEvent(e)) { … Changed なら field.Text() を自分の値へ … }
//   UI の命令 field: field.Press / Drag / SetBox
//   1 フレーム進めて命令を受け終えたら: field.Update(winPerPt)
//   状態: "field": field.StateJson()
#pragma once

#include "LineEdit.h"

#include <SDL3/SDL.h>
#include <functional>
#include <string>

namespace kzpocket::sdl {

class TextFieldInput {
public:
	enum class Result {
		Ignored,   ///< 自分の分ではない (アプリのショートカットなどに使ってよい)
		Handled,   ///< 使った (カーソルや変換中の文字が変わったなど。文字列はそのまま)
		Changed,   ///< 文字列が変わった
		Submit,    ///< Enter
		Cancel,    ///< Esc
		Next,      ///< Tab
		Prev,      ///< Shift + Tab
	};
	/// 文字を出す所 (枠と余白を除いた内側)。論理 px
	struct Box { float x = 0, y = 0, w = 0, h = 0; };
	using Measure = std::function<float(const std::string &utf8)>;

	/// window は空でもよい (snapshot のとき。IME は動かさない)
	TextFieldInput(SDL_Window *window, Measure measure) : window_(window), measure_(std::move(measure)) {}

	bool Focused() const { return focused_; }
	bool Focused(const std::string &name) const { return focused_ && name_ == name; }
	const std::string &Name() const { return name_; }
	const std::string &Text() const { return edit_.Text(); }
	bool Composing() const { return !preedit_.empty(); }
	/// 入力中の欄の文字列をアプリから置き換える
	void SetText(const std::string &text);

	/// 欄へ入力を移す (プログラムから。全部を選んだ状態で始める)
	void Focus(const std::string &name, const std::string &text);
	void Blur();

	/// 欄が押された。x は box の左端から。text はその欄の今の文字列
	void Press(const std::string &name, const std::string &text, const Box &box, float x);
	void Drag(float x);
	void SetBox(const std::string &name, const Box &box);

	Result HandleEvent(const SDL_Event &e);
	/// UI を 1 フレーム進め、届いた命令を実行し終えたら呼ぶ。欄の外が押されていたら入力を終え、
	/// 候補の窓の場所を OS へ伝える。winPerPt: 論理 px → 窓の座標の倍率。入力を終えたら true
	bool Update(float winPerPt);

	/// 入力中の欄の状態 (JSON)。入力中でなければ null
	std::string StateJson();

private:
	Result HandleKey(const SDL_KeyboardEvent &k);
	void Begin(const std::string &name, const std::string &text);
	std::string Shown() const;                 // 変換中の文字を挟んだ文字列
	float X(const std::string &shown, size_t offset) const;
	size_t OffsetAt(float x) const;
	void Reveal(float caretX, float total);

	SDL_Window *window_;
	Measure measure_;
	LineEdit edit_;
	bool focused_ = false, blurPending_ = false;
	std::string name_, preedit_;
	size_t clauseStart_ = 0, clauseEnd_ = 0;   // 変換中の文節 (preedit_ のバイト位置)
	Box box_;
	float scroll_ = 0;
	int clicks_ = 1;
	SDL_Rect area_{};
	int areaCursor_ = -1;
};

} // namespace kzpocket::sdl
