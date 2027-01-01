//---------------------------------------------------------------------------
//!@file 重ねる画像を作る部分 (Overlay.h) と、読み上げの種類の名前 (A11y.h)
//---------------------------------------------------------------------------
#include "kzpocket/dialog/Overlay.h"

#include <algorithm>

namespace kzpocket { namespace dialog {

bool Composer::Prepare(const Screen& screen, const OverlayLogic& logic, bool changed)
{
	opaque_.clear();
	bounds_ = Area();
	for (const Area& r : logic.OpaqueRects()) {
		const int x0 = std::max(0, r.x), y0 = std::max(0, r.y), x1 = std::min(screen.Width(), r.x + r.w), y1 = std::min(screen.Height(), r.y + r.h);
		if (x1 <= x0 || y1 <= y0) continue;
		opaque_.push_back({ x0, y0, x1 - x0, y1 - y0 });
		if (bounds_.w == 0) { bounds_ = opaque_.back(); continue; }
		const int right = std::max(bounds_.x + bounds_.w, x1), bottom = std::max(bounds_.y + bounds_.h, y1);
		bounds_.x = std::min(bounds_.x, x0); bounds_.y = std::min(bounds_.y, y0);
		bounds_.w = right - bounds_.x; bounds_.h = bottom - bounds_.y;
	}
	if (!screen.Pixels()) bounds_ = Area();
	if (bounds_.w <= 0) return false;
	if (changed || logic.Masks() != shownMasks_ || bounds_ != shown_ || opaque_ != shownOpaque_) drawn_ = false;
	return !drawn_;
}

void Composer::Draw(const Screen& screen, const OverlayLogic& logic, uint32_t* to, Format format)
{
	const Area& all = bounds_;
	std::fill(to, to + (size_t)all.w * all.h, 0u);
	for (const Area& r : opaque_) {
		for (int y = 0; y < r.h; y++) {
			const uint8_t* s = screen.Pixels() + screen.Stride() * (r.y + y) + (size_t)r.x * 4;
			uint32_t* d = to + (size_t)all.w * (r.y - all.y + y) + (r.x - all.x);
			for (int x = 0; x < r.w; x++, s += 4) d[x] = 0xff000000u | (uint32_t)s[0] << 16 | (uint32_t)s[1] << 8 | s[2];
		}
	}
	for (const Mask& m : logic.Masks()) {
		const Area& in = opaque_.front();
		const int x0 = std::max({ m.x, m.clip.x, in.x }), y0 = std::max({ m.y, m.clip.y, in.y });
		const int x1 = std::min({ m.x + m.w, m.clip.x + m.clip.w, in.x + in.w }), y1 = std::min({ m.y + m.h, m.clip.y + m.clip.h, in.y + in.h });
		for (int y = y0; y < y1; y++) {
			const size_t line = (size_t)m.w * (y - m.y);
			uint32_t* d = to + (size_t)all.w * (y - all.y);
			for (int x = x0; x < x1; x++) {
				const uint32_t color = m.pixels ? m.pixels[line + (x - m.x)] : m.color;
				const int a = m.pixels ? (int)(color >> 24) : m.alpha[line + (x - m.x)];
				if (!a) continue;
				bool hidden = false;
				for (size_t i = 1; i < opaque_.size() && !hidden; i++) hidden = opaque_[i].Has(x, y);
				if (hidden) continue;
				uint32_t& at = d[x - all.x];
				uint32_t out = 0xff000000u;
				for (int s = 0; s <= 16; s += 8) {
					const int from = (at >> s) & 255, to8 = (color >> s) & 255;
					out |= (uint32_t)(from + ((to8 - from) * a + (to8 >= from ? 127 : -127)) / 255) << s;
				}
				at = out;
			}
		}
	}
	if (format == Format::Rgba) {
		uint8_t* p = reinterpret_cast<uint8_t*>(to);
		for (size_t i = 0, n = (size_t)all.w * all.h; i < n; i++, p += 4) {
			const uint32_t c = to[i];
			p[0] = (uint8_t)(c >> 16); p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)c; p[3] = (uint8_t)(c >> 24);
		}
	}
	drawn_ = true;
	shown_ = bounds_;
	shownOpaque_ = opaque_;
	shownMasks_ = logic.Masks();
}

//---------------------------------------------------------------------------
std::optional<a11y::role> a11y::role_from_name(const std::string& name)
{
	static const struct { const char* name; role value; } names[] = {
		{ "none", role::none }, { "group", role::generic }, { "generic", role::generic }, { "window", role::window }, { "dialog", role::dialog },
		{ "text", role::label }, { "label", role::label }, { "heading", role::heading }, { "image", role::image }, { "button", role::button },
		{ "toggle_button", role::toggle_button }, { "toggle button", role::toggle_button },
		{ "checkbox", role::check_box }, { "check_box", role::check_box }, { "check box", role::check_box },
		{ "radio_button", role::radio_button }, { "radio button", role::radio_button }, { "tab", role::tab }, { "slider", role::slider },
		{ "spin_button", role::spin_button }, { "spin button", role::spin_button }, { "menu_item", role::menu_item }, { "menu item", role::menu_item },
		{ "text_input", role::text_input }, { "edit", role::text_input },
		{ "multiline_text_input", role::multiline_text_input }, { "multiline edit", role::multiline_text_input },
		{ "progress", role::progress_indicator }, { "progress_indicator", role::progress_indicator }, { "progress bar", role::progress_indicator },
		{ "status", role::status }, { "list", role::list }, { "list_item", role::list_item }, { "list item", role::list_item },
		{ "combo_box", role::combo_box }, { "combo box", role::combo_box },
		{ "menu_bar", role::menu_bar }, { "menu bar", role::menu_bar }, { "menu", role::menu },
		{ "menu_item_check_box", role::menu_item_check_box }, { "menu_item_radio", role::menu_item_radio },
	};
	for (const auto& n : names) if (name == n.name) return n.value;
	return std::nullopt;
}

} } // namespace kzpocket::dialog
