#include <kzpocket/sdl/TextFieldInput.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace kzpocket::sdl {
namespace {

constexpr float kCaretWidth = 2.0f;

std::string quote(const std::string &s) {
	std::string out = "\"";
	for (const char ch : s) {
		const unsigned char c = static_cast<unsigned char>(ch);
		if (c == '"' || c == '\\') { out += '\\'; out += ch; }
		else if (c < 0x20) {
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\u%04x", c);
			out += buf;
		} else out += ch;
	}
	return out + "\"";
}

std::string number(float v) {
	// ロケールで小数点が変わらないように、1/100 の整数から組み立てる
	const long long n = std::llround(static_cast<double>(v) * 100.0);
	const long long a = n < 0 ? -n : n;
	std::string frac = std::to_string(a % 100);
	if (frac.size() < 2) frac = "0" + frac;
	return (n < 0 ? "-" : "") + std::to_string(a / 100) + "." + frac;
}

/// UTF-8 の n 文字目 (コードポイント) のバイト位置
size_t codepointOffset(const std::string &s, int n) {
	size_t i = 0;
	while (n > 0 && i < s.size()) {
		++i;
		while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
		--n;
	}
	return i;
}

} // namespace

void TextFieldInput::Begin(const std::string &name, const std::string &text) {
	if (Focused(name)) return;
	Blur();
	focused_ = true;
	name_ = name;
	edit_.SetText(text);
	scroll_ = 0;
	box_ = Box{};
	areaCursor_ = -1;
	if (window_) SDL_StartTextInput(window_);
}

void TextFieldInput::Focus(const std::string &name, const std::string &text) {
	blurPending_ = false;
	Begin(name, text);
	edit_.SelectAll();
}

void TextFieldInput::Blur() {
	blurPending_ = false;
	if (!focused_) return;
	focused_ = false;
	preedit_.clear();
	name_.clear();
	if (window_) SDL_StopTextInput(window_);
}

void TextFieldInput::SetText(const std::string &text) {
	preedit_.clear();
	edit_.SetText(text);
}

void TextFieldInput::Press(const std::string &name, const std::string &text, const Box &box, float x) {
	blurPending_ = false;
	const bool same = Focused(name);
	Begin(name, text);
	box_ = box;
	if (Composing()) return;   // 変換中の文字の上は IME に任せる
	const size_t at = OffsetAt(x);
	if (same && clicks_ >= 3) edit_.SelectAll();
	else if (clicks_ == 2) edit_.SelectWord(at);
	else edit_.SetCaret(at, same && (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
}

void TextFieldInput::Drag(float x) {
	// 2 回押し・3 回押しで選んだ範囲は、少し動いただけで崩さない
	if (!focused_ || Composing() || clicks_ > 1) return;
	edit_.SetCaret(OffsetAt(x), true);
}

void TextFieldInput::SetBox(const std::string &name, const Box &box) {
	if (Focused(name)) box_ = box;
}

std::string TextFieldInput::Shown() const {
	std::string s = edit_.Text();
	if (!preedit_.empty()) s.insert(edit_.Caret(), preedit_);
	return s;
}

float TextFieldInput::X(const std::string &shown, size_t offset) const { return measure_(shown.substr(0, offset)); }

size_t TextFieldInput::OffsetAt(float x) const {
	const std::string &s = edit_.Text();
	x += scroll_;
	std::vector<size_t> stops{0};
	while (stops.back() < s.size()) stops.push_back(LineEdit::Next(s, stops.back()));
	// 幅は後ろほど大きいので二分探索で挟み、近い方の切れ目にする
	size_t lo = 0, hi = stops.size() - 1;
	while (hi - lo > 1) {
		const size_t mid = (lo + hi) / 2;
		(X(s, stops[mid]) <= x ? lo : hi) = mid;
	}
	return x - X(s, stops[lo]) <= X(s, stops[hi]) - x ? stops[lo] : stops[hi];
}

void TextFieldInput::Reveal(float caretX, float total) {
	if (box_.w <= 0) return;   // まだ欄の大きさが届いていない
	if (caretX < scroll_) scroll_ = caretX;
	if (caretX + kCaretWidth > scroll_ + box_.w) scroll_ = caretX + kCaretWidth - box_.w;
	scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, total + kCaretWidth - box_.w));
}

TextFieldInput::Result TextFieldInput::HandleEvent(const SDL_Event &e) {
	if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
		// 欄が押されたなら、このあと UI から Press が届いて取り消される
		clicks_ = e.button.button == SDL_BUTTON_LEFT ? std::max<int>(1, e.button.clicks) : 1;
		blurPending_ = focused_;
		return Result::Ignored;
	}
	if (!focused_) return Result::Ignored;
	switch (e.type) {
	case SDL_EVENT_TEXT_EDITING: {
		const std::string text = e.edit.text ? e.edit.text : "";
		if (preedit_.empty() && text.empty()) return Result::Handled;
		// 変換が始まったら、選んでいた文字は置き換えられる
		const bool changed = preedit_.empty() && edit_.DeleteSelection();
		preedit_ = text;
		clauseStart_ = e.edit.start >= 0 ? codepointOffset(text, e.edit.start) : text.size();
		clauseEnd_ = e.edit.start >= 0 && e.edit.length > 0 ? codepointOffset(text, e.edit.start + e.edit.length) : clauseStart_;
		return changed ? Result::Changed : Result::Handled;
	}
	case SDL_EVENT_TEXT_INPUT:
		preedit_.clear();
		return edit_.Insert(e.text.text ? e.text.text : "") ? Result::Changed : Result::Handled;
	case SDL_EVENT_KEY_DOWN: return HandleKey(e.key);
	default: return Result::Ignored;
	}
}

TextFieldInput::Result TextFieldInput::HandleKey(const SDL_KeyboardEvent &k) {
	if (Composing()) return Result::Handled;   // 変換中のキーは IME のもの
	const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
#ifdef SDL_PLATFORM_APPLE
	const bool command = (k.mod & SDL_KMOD_GUI) != 0, word = (k.mod & SDL_KMOD_ALT) != 0, line = command;
#else
	const bool command = (k.mod & SDL_KMOD_CTRL) != 0, word = command, line = false;
	if ((k.mod & SDL_KMOD_ALT) && !(k.mod & SDL_KMOD_CTRL)) return Result::Ignored;   // Alt+F4・メニュー
#endif
	using M = LineEdit::Motion;
	const auto move = [&](M m) { edit_.Move(m, shift); return Result::Handled; };
	const auto edited = [](bool changed) { return changed ? Result::Changed : Result::Handled; };
	switch (k.key) {
	case SDLK_RETURN:
	case SDLK_KP_ENTER: return command ? Result::Ignored : Result::Submit;
	case SDLK_ESCAPE: return Result::Cancel;
	case SDLK_TAB: return command ? Result::Ignored : shift ? Result::Prev : Result::Next;
	case SDLK_LEFT: return move(line ? M::Home : word ? M::WordLeft : M::Left);
	case SDLK_RIGHT: return move(line ? M::End : word ? M::WordRight : M::Right);
	case SDLK_HOME: return move(M::Home);
	case SDLK_END: return move(M::End);
	case SDLK_BACKSPACE: return edited(edit_.Backspace(word));
	case SDLK_DELETE: return edited(edit_.Delete(word));
	default: break;
	}
	// AltGr (Ctrl + Alt) で打つ文字は、続く TEXT_INPUT で届く
	if (command && !(k.mod & SDL_KMOD_ALT)) {
		switch (k.key) {
		case SDLK_A: edit_.SelectAll(); return Result::Handled;
		case SDLK_C:
		case SDLK_X:
			if (!edit_.HasSelection()) return Result::Handled;
			SDL_SetClipboardText(edit_.SelectedText().c_str());
			return edited(k.key == SDLK_X && edit_.DeleteSelection());
		case SDLK_V: {
			char *t = SDL_GetClipboardText();
			const bool changed = t && edit_.Insert(t);
			SDL_free(t);
			return edited(changed);
		}
		case SDLK_Z: return edited(shift ? edit_.Redo() : edit_.Undo());
		case SDLK_Y: return edited(edit_.Redo());
		default: return Result::Ignored;
		}
	}
	// 文字のキーは TEXT_INPUT で届く。1 文字のショートカットに取られないように使ったことにする
	return k.key >= 0x20 && !(k.key & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) ? Result::Handled : Result::Ignored;
}

bool TextFieldInput::Update(float winPerPt) {
	if (blurPending_) {
		Blur();
		return true;
	}
	if (!focused_ || !window_ || box_.w <= 0) return false;
	const std::string shown = Shown();
	const float caret = X(shown, edit_.Caret() + (Composing() ? clauseStart_ : 0));
	Reveal(caret, X(shown, shown.size()));
	const SDL_Rect area{static_cast<int>(std::lround(box_.x * winPerPt)), static_cast<int>(std::lround(box_.y * winPerPt)),
	                    std::max(1, static_cast<int>(std::lround(box_.w * winPerPt))),
	                    std::max(1, static_cast<int>(std::lround(box_.h * winPerPt)))};
	const int cursor = static_cast<int>(std::lround((caret - scroll_) * winPerPt));
	if (cursor != areaCursor_ || !SDL_RectsEqual(&area, &area_)) {
		SDL_SetTextInputArea(window_, &area, cursor);
		area_ = area;
		areaCursor_ = cursor;
	}
	return false;
}

std::string TextFieldInput::StateJson() {
	if (!focused_) return "null";
	const std::string shown = Shown();
	const size_t at = edit_.Caret();
	const bool composing = Composing();
	const float caret = X(shown, at + (composing ? clauseStart_ : 0));
	Reveal(caret, X(shown, shown.size()));
	const auto range = [&](size_t from, size_t to) {
		const float x = X(shown, from);
		return "[" + number(x) + "," + number(X(shown, to) - x) + "]";
	};
	return "{\"name\":" + quote(name_) + ",\"text\":" + quote(shown) + ",\"caret\":" + number(caret) +
	       ",\"scroll\":" + number(scroll_) +
	       ",\"sel\":" + range(edit_.SelectionStart(), edit_.SelectionEnd()) +
	       ",\"pre\":" + (composing ? range(at, at + preedit_.size()) : "[0,0]") +
	       ",\"clause\":" + (composing ? range(at + clauseStart_, at + clauseEnd_) : "[0,0]") + "}";
}

} // namespace kzpocket::sdl
