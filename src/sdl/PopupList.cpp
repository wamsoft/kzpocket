#include <kzpocket/sdl/PopupList.h>

#include "JsonText.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace kzpocket::sdl {
namespace {

constexpr float kGap = 2, kTextPadding = 28;   // 欄との間 / 文字の左右の余白とスクロールの目印
constexpr int kWheelRows = 3;

} // namespace

bool PopupList::Open(const std::string &name, std::vector<Item> items, const std::string &value, const Box &anchor,
                     const Box &bounds, int maxRows) {
	open_ = false;
	if (items.empty()) return false;
	name_ = name;
	value_ = value;
	items_ = std::move(items);
	const int count = static_cast<int>(items_.size());
	current_ = -1;
	float w = anchor.w;
	for (int i = 0; i < count; ++i) {
		if (current_ < 0 && items_[i].value == value) current_ = i;
		w = std::max(w, std::ceil(measure_(items_[i].label)) + kTextPadding);
	}
	const float right = bounds.x + bounds.w, bottom = bounds.y + bounds.h;
	box_.w = std::min(w, bounds.w);
	box_.x = std::max(bounds.x, std::min(anchor.x, right - box_.w));

	const float below = bottom - (anchor.y + anchor.h + kGap), above = anchor.y - kGap - bounds.y;
	const int want = std::clamp(maxRows, 1, count);
	const bool down = below >= want * kRowHeight + 2 * kPadding || below >= above;
	const int fit = static_cast<int>(std::floor(((down ? below : above) - 2 * kPadding) / kRowHeight));
	rows_ = std::clamp(fit, 1, want);
	box_.h = rows_ * kRowHeight + 2 * kPadding;
	box_.y = down ? anchor.y + anchor.h + kGap : anchor.y - kGap - box_.h;
	box_.y = std::max(bounds.y, std::min(box_.y, bottom - box_.h));   // 1 行も入らないほど狭いとき

	cursor_ = current_;
	wheel_ = 0;
	ScrollTo(std::max(current_, 0) - rows_ / 2);
	open_ = true;
	return true;
}

void PopupList::ScrollTo(int top) { top_ = std::clamp(top, 0, static_cast<int>(items_.size()) - rows_); }

void PopupList::MoveTo(int index) {
	cursor_ = std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
	if (cursor_ < top_) ScrollTo(cursor_);
	else if (cursor_ >= top_ + rows_) ScrollTo(cursor_ - rows_ + 1);
}

PopupList::Result PopupList::Pick(int index) {
	if (!open_) return Result::Ignored;   // 閉じたあとに届いた命令
	if (index < 0 || index >= static_cast<int>(items_.size())) return Result::Handled;
	value_ = items_[index].value;
	open_ = false;
	return Result::Chosen;
}

PopupList::Result PopupList::HandleEvent(const SDL_Event &e) {
	if (!open_) return Result::Ignored;
	switch (e.type) {
	case SDL_EVENT_WINDOW_RESIZED:
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
	case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: open_ = false; return Result::Ignored;
	case SDL_EVENT_MOUSE_WHEEL: {
		wheel_ -= e.wheel.y * kWheelRows;
		const int rows = static_cast<int>(wheel_);
		wheel_ -= static_cast<float>(rows);
		ScrollTo(top_ + rows);
		return Result::Handled;
	}
	case SDL_EVENT_TEXT_INPUT:
	case SDL_EVENT_TEXT_EDITING: return Result::Handled;
	case SDL_EVENT_KEY_DOWN: break;
	default: return Result::Ignored;
	}
	if (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) {
		// ショートカットはアプリへ通す。何が起きるか分からないので閉じておく。修飾キーだけのときは閉じない
		if (e.key.key >= SDLK_LCTRL && e.key.key <= SDLK_RGUI) return Result::Ignored;
		open_ = false;
		return Result::Ignored;
	}
	const int last = static_cast<int>(items_.size()) - 1;
	switch (e.key.key) {
	case SDLK_UP: MoveTo(cursor_ < 0 ? last : cursor_ - 1); break;
	case SDLK_DOWN: MoveTo(cursor_ + 1); break;
	case SDLK_HOME: MoveTo(0); break;
	case SDLK_END: MoveTo(last); break;
	case SDLK_PAGEUP: MoveTo(std::max(cursor_, 0) - rows_); break;
	case SDLK_PAGEDOWN: MoveTo(std::max(cursor_, 0) + rows_); break;
	case SDLK_RETURN:
	case SDLK_KP_ENTER: return Pick(cursor_);
	case SDLK_ESCAPE:
	case SDLK_TAB: open_ = false; return Result::Closed;
	default: break;
	}
	return Result::Handled;
}

std::string PopupList::StateJson() const {
	if (!open_) return "null";
	const auto count = static_cast<float>(items_.size());
	const float inner = rows_ * kRowHeight;
	std::string s = "{\"name\":" + quote(name_) + ",\"box\":[" + number(box_.x) + "," + number(box_.y) + "," + number(box_.w) +
	                "," + number(box_.h) + "],\"row\":" + number(kRowHeight) + ",\"bar\":[" + number(inner * top_ / count) + "," +
	                number(rows_ < static_cast<int>(items_.size()) ? inner * rows_ / count : 0.0f) + "],\"rows\":[";
	for (int i = top_; i < top_ + rows_; ++i) {
		if (i > top_) s += ",";
		s += "{\"index\":" + std::to_string(i) + ",\"label\":" + quote(items_[i].label) +
		     ",\"on\":" + (i == current_ ? "true" : "false") + ",\"cursor\":" + (i == cursor_ ? "true" : "false") + "}";
	}
	return s + "]}";
}

} // namespace kzpocket::sdl
