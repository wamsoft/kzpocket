// 1 行の文字の編集 (文字列・カーソル・選択・元に戻す)。窓も描画も知らない
//
// 位置はすべて UTF-8 のバイト位置で、見た目の 1 文字の切れ目にだけ止まる (結合文字・異体字セレクタ・
// ZWJ でつないだ絵文字・肌の色・国旗の途中には入らない)
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace kzpocket::sdl {

class LineEdit {
public:
	enum class Motion { Left, Right, WordLeft, WordRight, Home, End };

	/// 置き換えて、カーソルを末尾へ。元に戻すための記録は捨てる
	void SetText(const std::string &text);
	const std::string &Text() const { return text_; }

	size_t Caret() const { return caret_; }
	size_t SelectionStart() const { return caret_ < anchor_ ? caret_ : anchor_; }
	size_t SelectionEnd() const { return caret_ < anchor_ ? anchor_ : caret_; }
	bool HasSelection() const { return caret_ != anchor_; }
	std::string SelectedText() const { return text_.substr(SelectionStart(), SelectionEnd() - SelectionStart()); }

	/// 選択を置き換えて入れる。改行とタブは空白に、ほかの制御文字は捨てる。変わったら true
	bool Insert(const std::string &utf8);
	/// 選択があればそれを、無ければカーソルの前 (Backspace) / 後ろ (Delete) の 1 文字か 1 語を消す
	bool Backspace(bool word = false);
	bool Delete(bool word = false);
	bool DeleteSelection();

	/// extend: 選択を伸ばす (Shift)。伸ばさずに左右へ動くと、選択の端へ移る
	void Move(Motion motion, bool extend);
	void SetCaret(size_t offset, bool extend);
	void SelectAll();
	/// offset にある語 (同じ種類の文字の並び) を選ぶ
	void SelectWord(size_t offset);

	bool Undo();
	bool Redo();

	/// 1 文字の切れ目。端では動かない
	static size_t Next(const std::string &text, size_t offset);
	static size_t Prev(const std::string &text, size_t offset);

private:
	struct Step { std::string text; size_t caret, anchor; };
	enum class Run { None, Typing, Backward, Forward };   // 続けて打った分は 1 回で戻す

	void Record(Run run);
	void Restore(Step &step);
	bool Erase(size_t from, size_t to, Run run);
	size_t WordLeft(size_t offset) const;
	size_t WordRight(size_t offset) const;

	std::string text_;
	size_t caret_ = 0, anchor_ = 0;
	std::vector<Step> undo_, redo_;
	Run run_ = Run::None;
};

} // namespace kzpocket::sdl
