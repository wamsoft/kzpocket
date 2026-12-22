#include <kzpocket/sdl/LineEdit.h>

#include <kzpocket/Utf.h>

#include <algorithm>
#include <utility>

namespace kzpocket::sdl {
namespace {

constexpr size_t kHistory = 200;

bool continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

uint32_t codepointAt(const std::string &s, size_t offset) {
	size_t i = offset;
	return i < s.size() ? NextCodepoint(s, i) : 0;
}
size_t nextCodepoint(const std::string &s, size_t i) {
	if (i < s.size()) ++i;
	while (i < s.size() && continuation(s[i])) ++i;
	return i;
}
size_t prevCodepoint(const std::string &s, size_t i) {
	if (i > 0) --i;
	while (i > 0 && continuation(s[i])) --i;
	return i;
}

/// 前の文字に付く文字 (結合文字・濁点・異体字セレクタ・肌の色・ZWJ)
bool extends(uint32_t c) {
	return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1DC0 && c <= 0x1DFF) ||
	       (c >= 0x20D0 && c <= 0x20FF) || c == 0x3099 || c == 0x309A || (c >= 0xFE00 && c <= 0xFE0F) ||
	       (c >= 0xFE20 && c <= 0xFE2F) || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F) ||
	       (c >= 0xE0100 && c <= 0xE01EF) || c == 0x200D;
}
bool regional(uint32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }

/// 語の切れ目に使う文字の種類
int kind(uint32_t c) {
	if (c == ' ' || c == 0x3000 || c == 0xA0) return 0;
	if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_') return 1;
	if (c >= 0x3041 && c <= 0x309F) return 2;                                        // ひらがな
	if ((c >= 0x30A1 && c <= 0x30FA) || (c >= 0x30FC && c <= 0x30FF) || (c >= 0xFF66 && c <= 0xFF9F)) return 3;
	if (c == 0x3005 || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x3FFFF))
		return 4;                                                                    // 漢字
	if ((c >= 0xFF10 && c <= 0xFF19) || (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A)) return 1;
	if ((c >= 0xC0 && c <= 0x24F) || (c >= 0x370 && c <= 0x52F) || (c >= 0xAC00 && c <= 0xD7A3)) return 1;
	return 5;                                                                        // 記号
}

std::string singleLine(const std::string &s) {
	std::string out;
	for (size_t i = 0; i < s.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(s[i]);
		if (c == '\r' && i + 1 < s.size() && s[i + 1] == '\n') continue;
		if (c == '\n' || c == '\r' || c == '\t') out += ' ';
		else if (c >= 0x20 && c != 0x7F) out += s[i];
	}
	return out;
}

} // namespace

size_t LineEdit::Next(const std::string &s, size_t i) {
	if (i >= s.size()) return s.size();
	uint32_t c = codepointAt(s, i);
	i = nextCodepoint(s, i);
	if (regional(c) && regional(codepointAt(s, i))) return nextCodepoint(s, i);
	while (i < s.size()) {
		const uint32_t n = codepointAt(s, i);
		if (!extends(n) && c != 0x200D) break;
		c = n;
		i = nextCodepoint(s, i);
	}
	return i;
}

size_t LineEdit::Prev(const std::string &s, size_t i) {
	// 国旗などは前からしか切れ目が決まらないので、先頭からたどる (1 行の長さなので十分速い)
	size_t at = 0;
	while (at < i) {
		const size_t n = Next(s, at);
		if (n >= i) break;
		at = n;
	}
	return at;
}

void LineEdit::SetText(const std::string &text) {
	text_ = singleLine(text);
	caret_ = anchor_ = text_.size();
	undo_.clear();
	redo_.clear();
	run_ = Run::None;
}

void LineEdit::Record(Run run) {
	redo_.clear();
	if (run == Run::None || run != run_) {
		undo_.push_back({text_, caret_, anchor_});
		if (undo_.size() > kHistory) undo_.erase(undo_.begin());
	}
	run_ = run;
}

bool LineEdit::Insert(const std::string &utf8) {
	const std::string add = singleLine(utf8);
	if (add.empty()) return false;
	Record(HasSelection() || Next(add, 0) != add.size() ? Run::None : Run::Typing);
	const size_t at = SelectionStart();
	text_.replace(at, SelectionEnd() - at, add);
	caret_ = anchor_ = at + add.size();
	return true;
}

bool LineEdit::Erase(size_t from, size_t to, Run run) {
	if (from >= to) return false;
	Record(run);
	text_.erase(from, to - from);
	caret_ = anchor_ = from;
	return true;
}

bool LineEdit::DeleteSelection() { return Erase(SelectionStart(), SelectionEnd(), Run::None); }

bool LineEdit::Backspace(bool word) {
	if (HasSelection()) return DeleteSelection();
	return Erase(word ? WordLeft(caret_) : Prev(text_, caret_), caret_, word ? Run::None : Run::Backward);
}

bool LineEdit::Delete(bool word) {
	if (HasSelection()) return DeleteSelection();
	return Erase(caret_, word ? WordRight(caret_) : Next(text_, caret_), word ? Run::None : Run::Forward);
}

size_t LineEdit::WordLeft(size_t i) const {
	while (i > 0 && kind(codepointAt(text_, Prev(text_, i))) == 0) i = Prev(text_, i);
	if (i == 0) return 0;
	const int k = kind(codepointAt(text_, Prev(text_, i)));
	while (i > 0 && kind(codepointAt(text_, Prev(text_, i))) == k) i = Prev(text_, i);
	return i;
}

size_t LineEdit::WordRight(size_t i) const {
	if (i >= text_.size()) return text_.size();
	const int k = kind(codepointAt(text_, i));
	while (i < text_.size() && kind(codepointAt(text_, i)) == k) i = Next(text_, i);
	while (i < text_.size() && kind(codepointAt(text_, i)) == 0) i = Next(text_, i);
	return i;
}

void LineEdit::Move(Motion motion, bool extend) {
	size_t to = caret_;
	switch (motion) {
	case Motion::Left: to = !extend && HasSelection() ? SelectionStart() : Prev(text_, caret_); break;
	case Motion::Right: to = !extend && HasSelection() ? SelectionEnd() : Next(text_, caret_); break;
	case Motion::WordLeft: to = WordLeft(caret_); break;
	case Motion::WordRight: to = WordRight(caret_); break;
	case Motion::Home: to = 0; break;
	case Motion::End: to = text_.size(); break;
	}
	SetCaret(to, extend);
}

void LineEdit::SetCaret(size_t offset, bool extend) {
	offset = std::min(offset, text_.size());
	// 1 文字の途中なら前の切れ目へ
	if (offset > 0 && offset < text_.size()) {
		const size_t p = Prev(text_, offset);
		if (Next(text_, p) != offset) offset = p;
	}
	caret_ = offset;
	if (!extend) anchor_ = offset;
	run_ = Run::None;
}

void LineEdit::SelectAll() {
	anchor_ = 0;
	caret_ = text_.size();
	run_ = Run::None;
}

void LineEdit::SelectWord(size_t offset) {
	if (text_.empty()) return;
	SetCaret(offset, false);
	size_t from = caret_ < text_.size() ? caret_ : Prev(text_, caret_);
	size_t to = Next(text_, from);
	const int k = kind(codepointAt(text_, from));
	while (from > 0 && kind(codepointAt(text_, Prev(text_, from))) == k) from = Prev(text_, from);
	while (to < text_.size() && kind(codepointAt(text_, to)) == k) to = Next(text_, to);
	anchor_ = from;
	caret_ = to;
}

void LineEdit::Restore(Step &step) {
	std::swap(text_, step.text);
	std::swap(caret_, step.caret);
	std::swap(anchor_, step.anchor);
	run_ = Run::None;
}

bool LineEdit::Undo() {
	if (undo_.empty()) return false;
	Step s = std::move(undo_.back());
	undo_.pop_back();
	Restore(s);
	redo_.push_back(std::move(s));
	return true;
}

bool LineEdit::Redo() {
	if (redo_.empty()) return false;
	Step s = std::move(redo_.back());
	redo_.pop_back();
	Restore(s);
	undo_.push_back(std::move(s));
	return true;
}

} // namespace kzpocket::sdl
