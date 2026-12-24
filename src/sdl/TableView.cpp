#include <kzpocket/sdl/TableView.h>

#include "JsonText.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace kzpocket::sdl {
namespace {

constexpr float kWide = 300;      // これより広い列は、入りきらないときに折り返す
constexpr float kMinWide = 220;   // 折り返す列の幅の下限 (これでも入らなければ横へスクロール)
constexpr float kStep = 60;       // 矢印のキーで動かす量

/// i の位置の 1 文字を読んで進める
uint32_t next(const std::string &s, size_t &i) {
	const unsigned char c = static_cast<unsigned char>(s[i]);
	const size_t n = std::min<size_t>(c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, s.size() - i);
	uint32_t cp = n == 1 ? c : c & (0xFFu >> (n + 1));
	for (size_t k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
	i += n;
	return cp;
}

float advance(uint32_t cp) {
	if (cp >= 0x250 && cp < 0xFF61) return TableView::kEm;
	float em = 1.0f;
	if (cp < 0x80) {
		switch (cp) {
		case ' ': case '\t': case '.': case ',': case ':': case ';': case '\'': case '|': case '!': case 'i': case 'l': em = 0.36f; break;
		case 'W': case 'M': case '@': case '%': case 'm': case 'w': em = 0.95f; break;
		default: em = cp >= 'A' && cp <= 'Z' ? 0.72f : 0.62f;
		}
	} else if (cp < 0x250) {
		em = 0.7f;    // アクセント付きの欧文など
	} else if (cp >= 0xFF61 && cp <= 0xFF9F) {
		em = 0.55f;   // 半角カナ
	}
	return em * TableView::kEm;
}

bool isWord(uint32_t cp) { return cp < 0x250 && cp > ' '; }

/// 行の頭に置かない字
bool noStart(uint32_t cp) {
	switch (cp) {
	case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0x300D: case 0x300F: case 0xFF09: case 0x3011:
	case 0xFF01: case 0xFF1F: case 0x30FC: case 0x2026: case 0x3063: case 0x30C3: return true;
	default: return false;
	}
}

/// s を width で折り返し、行ごとに take(始め, 終わり) (バイト位置) を呼ぶ。take が false を返したらやめる
template <class F>
void breakLines(const std::string &s, float width, const F &take) {
	struct Char { uint32_t cp; size_t pos; };
	static thread_local std::vector<Char> line;   // 今の行の文字 (何万回も呼ぶので、確保した場所を使い回す)
	line.clear();
	float w = 0;
	size_t start = 0;
	for (size_t i = 0; i < s.size();) {
		const size_t pos = i;
		const uint32_t cp = next(s, i);
		if (cp == '\r') continue;
		if (cp == '\n') {
			if (!take(start, pos)) return;
			start = i;
			line.clear();
			w = 0;
			continue;
		}
		const float a = advance(cp);
		if (w + a > width && !line.empty()) {
			line.push_back({cp, pos});
			size_t cut = line.size() - 1;
			if (isWord(cp)) {   // 欧文の単語の途中では割らない
				while (cut > 0 && isWord(line[cut - 1].cp)) --cut;
			} else {
				while (cut > 0 && noStart(line[cut].cp)) --cut;
			}
			if (cut == 0) cut = line.size() - 1;   // 1 行に収まらない単語はそのまま割る
			if (!take(start, line[cut].pos)) return;
			start = line[cut].pos;
			line.erase(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(cut));
			w = 0;
			for (const Char &c : line) w += advance(c.cp);
			continue;
		}
		line.push_back({cp, pos});
		w += a;
	}
	take(start, s.size());
}

size_t countLines(const std::string &s, float width) {
	size_t n = 0;
	breakLines(s, width, [&](size_t, size_t) { return ++n < TableView::kMaxLines; });
	return n;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

/// key (小文字にしてある) を含むか
bool contains(const std::string &s, const std::string &key) {
	return std::search(s.begin(), s.end(), key.begin(), key.end(), [](char a, char b) { return lower(a) == b; }) != s.end();
}

const std::string &cell(const std::vector<std::string> &row, size_t i) {
	static const std::string none;
	return i < row.size() ? row[i] : none;
}

bool isNumber(const std::string &s) {
	bool digit = false;
	for (size_t i = 0; i < s.size(); ++i) {
		const char c = s[i];
		if (c >= '0' && c <= '9') digit = true;
		else if (!((c == '-' || c == '+') && i == 0) && c != '.' && c != ',' && !(c == '%' && i + 1 == s.size())) return false;
	}
	return digit;
}

} // namespace

std::vector<std::vector<std::string>> ParseDelimited(const std::string &text, char separator) {
	std::vector<std::vector<std::string>> rows;
	std::vector<std::string> row;
	std::string cur;
	bool quoted = false, any = false;
	const auto endRow = [&] {
		row.push_back(std::move(cur));
		cur.clear();
		rows.push_back(std::move(row));
		row.clear();
		any = false;
	};
	for (size_t i = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; i < text.size(); ++i) {
		char c = text[i];
		if (c == '\r') {   // 改行を LF にそろえる
			if (i + 1 < text.size() && text[i + 1] == '\n') continue;
			c = '\n';
		}
		if (quoted) {
			if (c != '"') cur.push_back(c);
			else if (i + 1 < text.size() && text[i + 1] == '"') cur.push_back(text[++i]);
			else quoted = false;
		} else if (c == '\n') {
			endRow();
		} else {
			any = true;
			if (c == '"' && cur.empty()) {
				quoted = true;
			} else if (c == separator) {
				row.push_back(std::move(cur));
				cur.clear();
			} else {
				cur.push_back(c);
			}
		}
	}
	if (any) endRow();
	return rows;
}

TableData MakeTable(std::vector<std::vector<std::string>> rows, bool header) {
	TableData t;
	size_t count = 0;
	for (const auto &r : rows) count = std::max(count, r.size());
	if (header && !rows.empty()) {
		t.columns = std::move(rows.front());
		rows.erase(rows.begin());
		t.columns.resize(count);
	} else {
		for (size_t c = 0; c < count; ++c) {   // A … Z, AA …
			std::string name;
			for (size_t n = c + 1; n > 0; n = (n - 1) / 26) name.insert(name.begin(), static_cast<char>('A' + (n - 1) % 26));
			t.columns.push_back(std::move(name));
		}
	}
	t.rows = std::move(rows);
	for (size_t c = 0; c < count; ++c) {
		bool any = false, all = true;
		for (const auto &r : t.rows) {
			const std::string &s = cell(r, c);
			if (s.empty()) continue;
			any = true;
			if (!(all = isNumber(s))) break;
		}
		t.number.push_back(any && all);
	}
	return t;
}

float TableView::TextWidth(const std::string &s) {
	float w = 0, best = 0;
	for (size_t i = 0; i < s.size();) {
		const uint32_t cp = next(s, i);
		if (cp == '\n') {
			best = std::max(best, w);
			w = 0;
		} else if (cp != '\r') {
			w += advance(cp);
		}
	}
	return std::max(best, w);
}

std::vector<std::string> TableView::Wrap(const std::string &s, float width, size_t maxLines) {
	std::vector<std::string> out;
	breakLines(s, width, [&](size_t from, size_t to) {
		if (out.size() == maxLines) {   // まだ続きがある
			out.back() += "\xE2\x80\xA6";
			return false;
		}
		std::string line = s.substr(from, to - from);
		line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
		std::replace(line.begin(), line.end(), '\t', ' ');
		out.push_back(std::move(line));
		return true;
	});
	return out;
}

void TableView::Set(std::shared_ptr<const TableData> data, const Place &place) {
	data_ = std::move(data);
	filter_ = place.filter;
	scrollX_ = place.x;
	scrollY_ = place.y;
	drag_ = 0;
	natural_.clear();
	multiline_.clear();
	widths_.clear();
	lefts_.clear();
	lines_.clear();
	order_.clear();
	tops_.clear();
	ClearSelection();
	if (!data_) return;
	const size_t count = data_->columns.size();
	std::vector<float> w(count);
	multiline_.assign(count, false);
	for (size_t c = 0; c < count; ++c) w[c] = std::min(kWide - 2 * kPadX - 4, TextWidth(data_->columns[c]));
	for (const auto &r : data_->rows) {
		for (size_t c = 0; c < std::min(count, r.size()); ++c) {
			w[c] = std::max(w[c], TextWidth(r[c]));
			if (!multiline_[c] && r[c].find('\n') != std::string::npos) multiline_[c] = true;
		}
	}
	for (const float x : w) natural_.push_back(std::ceil(x) + 2 * kPadX + 4);
	LayoutColumns();
}

void TableView::SetSize(float w, float h) {
	const bool resized = w != w_;
	w_ = w;
	h_ = h;
	if (!data_) return;
	if (resized) LayoutColumns();
	else Clamp();
}

void TableView::LayoutColumns() {
	std::vector<float> widths = natural_;
	float fixed = 0, wide = 0;
	for (const float n : natural_) (n > kWide ? wide : fixed) += n;
	if (wide > 0 && fixed + wide > ViewW()) {
		const float room = ViewW() - fixed;
		for (float &w : widths) {
			if (w > kWide) w = std::floor(std::max(kMinWide, room * w / wide));
		}
	}
	if (widths == widths_) return Clamp();
	widths_ = std::move(widths);
	lefts_.assign(1, 0.0);
	for (const float w : widths_) lefts_.push_back(lefts_.back() + w);
	lines_.assign(data_->rows.size(), 1);
	for (size_t c = 0; c < widths_.size(); ++c) {
		if (widths_[c] >= natural_[c] && !multiline_[c]) continue;
		const float room = widths_[c] - 2 * kPadX;
		for (size_t r = 0; r < data_->rows.size(); ++r) {
			const std::string &s = cell(data_->rows[r], c);
			if (static_cast<float>(s.size()) * kEm <= room && (!multiline_[c] || s.find('\n') == std::string::npos)) continue;   // 短い
			lines_[r] = std::max(lines_[r], static_cast<unsigned char>(countLines(s, room)));
		}
	}
	ApplyFilter();
}

void TableView::ApplyFilter() {
	std::string key = filter_;
	std::transform(key.begin(), key.end(), key.begin(), lower);
	// 選んでいる行は、並びが変わっても同じ行を指すようにする
	const bool selected = HasSelection();
	const size_t a = selected ? order_[selA_] : 0, b = selected ? order_[selB_] : 0;
	ClearSelection();
	order_.clear();
	tops_.assign(1, 0.0);
	for (size_t r = 0; r < data_->rows.size(); ++r) {
		const auto &row = data_->rows[r];
		if (!key.empty() && std::none_of(row.begin(), row.end(), [&](const std::string &s) { return contains(s, key); })) continue;
		if (selected && r == a) selA_ = order_.size();
		if (selected && r == b) selB_ = order_.size();
		order_.push_back(r);
		tops_.push_back(tops_.back() + lines_[r] * kLine + 2 * kPadY);
	}
	if (selA_ == kNone || selB_ == kNone) ClearSelection();
	Clamp();
}

void TableView::SetFilter(const std::string &text) {
	if (text == filter_) return;
	filter_ = text;
	if (!data_) return;
	scrollY_ = 0;
	ApplyFilter();
}

float TableView::ViewH() const {
	return std::max(kLine, h_ - kHead - (ContentW() > ViewW() + 0.5 ? ScrollBar::kThick : 0.0f));
}

void TableView::Clamp() {
	scrollX_ = std::clamp(scrollX_, 0.0, std::max(0.0, ContentW() - ViewW()));
	scrollY_ = std::clamp(scrollY_, 0.0, std::max(0.0, ContentH() - ViewH()));
}

void TableView::ScrollBy(double dx, double dy) {
	scrollX_ += dx;
	scrollY_ += dy;
	Clamp();
}

void TableView::ScrollPage(int pages) { ScrollBy(0, pages * std::max(kLine, ViewH() - kLine * 2)); }

void TableView::ScrollToEdge(bool end) {
	scrollY_ = end ? ContentH() : 0.0;
	Clamp();
}

void TableView::Reveal(size_t shown) {
	if (tops_[shown] < scrollY_) scrollY_ = tops_[shown];
	else if (tops_[shown + 1] > scrollY_ + ViewH()) scrollY_ = std::min(tops_[shown], tops_[shown + 1] - ViewH());
	Clamp();
}

bool TableView::HandleKey(const SDL_KeyboardEvent &k) {
	if (!data_ || (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI))) return false;
	const bool shift = (k.mod & SDL_KMOD_SHIFT) != 0;
	switch (k.key) {
	case SDLK_UP:
	case SDLK_DOWN: {
		const bool down = k.key == SDLK_DOWN;
		if (!HasSelection()) {
			ScrollBy(0, down ? kStep : -kStep);
			return true;
		}
		if (down && selB_ + 1 < order_.size()) ++selB_;
		if (!down && selB_ > 0) --selB_;
		if (!shift) selA_ = selB_;
		Reveal(selB_);
		return true;
	}
	case SDLK_LEFT: ScrollBy(-kStep, 0); return true;
	case SDLK_RIGHT: ScrollBy(kStep, 0); return true;
	case SDLK_PAGEUP: ScrollPage(-1); return true;
	case SDLK_PAGEDOWN: ScrollPage(1); return true;
	case SDLK_SPACE: ScrollPage(shift ? -1 : 1); return true;
	case SDLK_HOME: ScrollToEdge(false); return true;
	case SDLK_END: ScrollToEdge(true); return true;
	default: return false;
	}
}

ScrollBar TableView::Bar(bool vertical) const {
	ScrollBar b;
	b.vertical = vertical;
	if (!data_) return b;
	if (vertical) {
		b.x = ViewW();
		b.y = kHead;
		b.w = ScrollBar::kThick;
		b.h = ViewH();
		b.view = ViewH();
		b.content = ContentH();
		b.pos = scrollY_;
	} else {
		b.y = kHead + ViewH();
		b.w = ViewW();
		b.h = ScrollBar::kThick;
		b.view = ViewW();
		b.content = ContentW();
		b.pos = scrollX_;
	}
	return b;
}

bool TableView::PressBar(float x, float y) {
	for (int i = 1; i <= 2; ++i) {
		const ScrollBar b = Bar(i == 1);
		if (!b.Contains(x, y)) continue;
		// つまみの外を押したら、つまみの真ん中をそこへ持ってくる
		drag_ = i;
		grab_ = b.Along(x, y) - b.ThumbAt();
		if (grab_ < 0 || grab_ > b.Thumb()) grab_ = b.Thumb() / 2;
		DragBar(x, y);
		return true;
	}
	return false;
}

void TableView::DragBar(float x, float y) {
	if (!drag_) return;
	const ScrollBar b = Bar(drag_ == 1);
	if (!b.Visible()) return;
	(drag_ == 1 ? scrollY_ : scrollX_) = b.PosAt(b.Along(x, y) - grab_);
	Clamp();
}

void TableView::SelectRow(size_t row, bool extend) {
	const auto it = std::lower_bound(order_.begin(), order_.end(), row);
	if (it == order_.end() || *it != row) return;
	selB_ = static_cast<size_t>(it - order_.begin());
	if (!extend || selA_ == kNone) selA_ = selB_;
}

void TableView::SelectAll() {
	if (order_.empty()) return;
	selA_ = 0;
	selB_ = order_.size() - 1;
}

std::string TableView::SelectedText() const {
	std::string out;
	if (!HasSelection()) return out;
	for (size_t i = std::min(selA_, selB_); i <= std::max(selA_, selB_); ++i) {
		const auto &row = data_->rows[order_[i]];
		for (size_t c = 0; c < data_->columns.size(); ++c) {
			if (c) out += '\t';
			const std::string &s = cell(row, c);
			if (s.find_first_of("\t\n\r\"") == std::string::npos) {
				out += s;
				continue;
			}
			out += '"';
			for (const char ch : s) {
				if (ch == '"') out += '"';
				out += ch;
			}
			out += '"';
		}
		out += '\n';
	}
	return out;
}

std::string TableView::StateJson() const {
	if (!data_) return "null";
	const auto bar = [&](bool vertical) {
		const ScrollBar b = Bar(vertical);
		return "[" + number(b.ThumbAt()) + "," + number(b.Visible() ? b.Thumb() : 0.0f) + "]";
	};
	const auto linked = [&](const std::vector<std::string> &row) {
		if (data_->linkColumn < 0) return false;
		const std::string &s = cell(row, static_cast<size_t>(data_->linkColumn));
		return !s.empty() && s != "0";
	};
	// 見えている列と行だけを送る
	const size_t columns = widths_.size();
	size_t c0 = 0;
	while (c0 + 1 < columns && lefts_[c0 + 1] <= scrollX_) ++c0;
	size_t c1 = c0;
	while (c1 < columns && lefts_[c1] < scrollX_ + w_) ++c1;   // 見出しはスクロールバーの上まで出る
	size_t r0 = static_cast<size_t>(std::upper_bound(tops_.begin(), tops_.end(), scrollY_) - tops_.begin());
	r0 = r0 > 0 ? r0 - 1 : 0;

	std::string s = "{\"w\":" + number(w_) + ",\"h\":" + number(h_) + ",\"viewW\":" + number(ViewW()) + ",\"viewH\":" + number(ViewH()) +
	                ",\"x\":" + number(columns ? static_cast<float>(lefts_[c0] - scrollX_) : 0.0f) +
	                ",\"y\":" + number(r0 < order_.size() ? static_cast<float>(tops_[r0] - scrollY_) : 0.0f) +
	                ",\"barV\":" + bar(true) + ",\"barH\":" + bar(false) + ",\"filter\":" + quote(filter_) +
	                ",\"shown\":" + std::to_string(order_.size()) + ",\"total\":" + std::to_string(data_->rows.size()) +
	                ",\"progress\":" + number(ContentH() > ViewH() ? static_cast<float>(scrollY_ / (ContentH() - ViewH()) * 100) : 100.0f) +
	                ",\"columns\":[";
	for (size_t c = c0; c < c1; ++c) {
		if (c > c0) s += ",";
		s += "{\"title\":" + quote(data_->columns[c]) + ",\"w\":" + number(widths_[c]) +
		     ",\"num\":" + (c < data_->number.size() && data_->number[c] ? "true" : "false") +
		     ",\"link\":" + (static_cast<int>(c) == data_->linkColumn ? "true" : "false") + "}";
	}
	s += "],\"rows\":[";
	const size_t from = std::min(selA_, selB_), to = std::max(selA_, selB_);
	for (size_t i = r0; i < order_.size() && tops_[i] < scrollY_ + ViewH(); ++i) {
		const size_t r = order_[i];
		if (i > r0) s += ",";
		s += "{\"index\":" + std::to_string(r) + ",\"h\":" + number(static_cast<float>(tops_[i + 1] - tops_[i])) +
		     ",\"link\":" + (linked(data_->rows[r]) ? "true" : "false") + ",\"sel\":" + (HasSelection() && i >= from && i <= to ? "true" : "false") + ",\"cells\":[";
		for (size_t c = c0; c < c1; ++c) {
			if (c > c0) s += ",";
			s += "[";
			const std::string &text = cell(data_->rows[r], c);
			if (!text.empty()) {
				const auto lines = Wrap(text, widths_[c] < natural_[c] ? widths_[c] - 2 * kPadX : 1e9f);
				for (size_t l = 0; l < lines.size(); ++l) s += (l ? "," : "") + quote(lines[l]);
			}
			s += "]";
		}
		s += "]}";
	}
	return s + "]}";
}

} // namespace kzpocket::sdl
