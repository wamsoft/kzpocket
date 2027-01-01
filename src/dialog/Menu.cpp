//---------------------------------------------------------------------------
//!@file メニューのバーと一覧の配置・操作・合成 (Menu.h)
//---------------------------------------------------------------------------
#include "kzpocket/dialog/Menu.h"

#include <algorithm>
#include <cmath>

namespace kzpocket { namespace dialog {

namespace {

// 色 (Windows 11 の標準メニューを測った値)
const char* const BarBg = "#ffffff";
const char* const BarLine = "#f0f0f0";
const char* const BarHot = "#f0f0f0";
const char* const BarOpen = "#f9f9f9";
const char* const MenuBg = "#f9f9f9";
const char* const MenuBorder = "#e5e5e5";
const char* const MenuHot = "#f0f0f0";
const char* const LineColor = "#d7d7d7";
const char* const Ink = "#000000";
const char* const InkOff = "#9f9f9f";
const char* const BarInkOff = "#6d6d6d";
enum { InkRgb = 0x000000, InkOffRgb = 0x9f9f9f };

size_t Next(const std::string& s, size_t p)
{
	if (p < s.size()) p++;
	while (p < s.size() && ((unsigned char)s[p] & 0xc0) == 0x80) p++;
	return p;
}
std::string Lower(std::string s)
{
	for (char& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
	return s;
}

struct Label {
	std::string text, right;
	std::string mnemonic;     // 小文字にしたもの
	size_t at = 0;            // text の中の位置
};
Label Parse(const MenuNode& n)
{
	Label l;
	size_t tab = n.caption.find('\t');
	const std::string s = n.caption.substr(0, tab);
	l.right = !n.shortcut.empty() ? n.shortcut : tab == std::string::npos ? std::string() : n.caption.substr(tab + 1);
	for (size_t p = 0; p < s.size();) {
		if (s[p] == '&') {
			if (++p >= s.size()) break;
			if (s[p] != '&') { l.at = l.text.size(); l.mnemonic = Lower(s.substr(p, Next(s, p) - p)); }
		}
		const size_t e = Next(s, p);
		l.text.append(s, p, e - p);
		p = e;
	}
	return l;
}
bool Answers(const MenuNode& n, const std::string& ch)
{
	if (n.Separator()) return false;
	const Label l = Parse(n);
	if (!l.mnemonic.empty()) return l.mnemonic == ch;
	return !l.text.empty() && Lower(l.text.substr(0, Next(l.text, 0))) == ch;   // & が無ければ先頭の字
}
bool Selectable(const MenuNode& n) { return n.visible && !n.Separator(); }

void Box(Group& g, int x, int y, int w, int h, const char* bg, int r = 0, const char* border = nullptr, int bw = 0)
{
	Item i;
	i.x = x; i.y = y; i.w = w; i.h = h; i.bg = bg; i.radius = r;
	if (border) { i.border = border; i.borderWidth = bw; }
	g.items.push_back(std::move(i));
}
void Text(Group& g, int x, int y, int w, int h, const std::string& s, const char* color)
{
	if (s.empty()) return;
	Item i;
	i.x = x; i.y = y; i.w = w; i.h = h; i.text = s; i.color = color; i.size = TextSmall;
	g.items.push_back(std::move(i));
}

} // anonymous

// 「開く(O)...」のように足してある選ぶためのキーは、別に伝えるので外す
std::string MenuCaption(const MenuNode& n, std::string* right)
{
	const Label l = Parse(n);
	std::string s = l.text;
	const size_t e = Next(s, l.at);
	if (!l.mnemonic.empty() && l.at > 1 && s[l.at - 1] == '(' && e < s.size() && s[e] == ')') s.erase(l.at - 1, e + 2 - l.at);
	if (right) *right = l.right;
	return s;
}

//---------------------------------------------------------------------------
// 開く・閉じる
//---------------------------------------------------------------------------
void Menu::Close()
{
	path_.clear();
	bar_ = temporary_ = popup_ = keys_ = outline_ = armed_ = false;
	barSel_ = barHover_ = pending_ = -1;
	scrolling_ = 0;
	slide_ = 1;
	Touch();
}

void Menu::Leaving(const MenuNode& node)
{
	for (const Level& l : path_) if (l.node->Within(&node)) { Close(); break; }
	// 番号で覚えているので、並びが変わる前に選択を外す
	for (Level& l : path_) if (l.node == node.parent) l.sel = -1;
	if (node.parent == root_) { barHover_ = -1; if (bar_ || !path_.empty()) Close(); }
	pending_ = -1;
	Touch();
}

void Menu::Popup(MenuNode& node, int x, int y, unsigned align)
{
	Close();
	if (node.children.empty()) return;
	popup_ = true;
	px_ = x; py_ = y; align_ = align;
	Level l;
	l.node = &node;
	path_.push_back(std::move(l));
	Touch();
}

void Menu::EnterBar(bool temporary)
{
	Close();
	if (!root_ || root_->children.empty()) return;
	if (!BarShown()) {
		if (!temporary) return;
		temporary_ = true;
		slide_ = 0; slideFrom_ = 0;
	}
	bar_ = keys_ = true;
	barSel_ = Step(*root_, -1, 1);
	Touch();
}

bool Menu::OpenMnemonic(const std::string& ch)
{
	if (!BarShown()) return false;
	for (size_t i = 0; i < root_->children.size(); i++) {
		MenuNode& n = *root_->children[i];
		if (!n.visible || Parse(n).mnemonic != ch) continue;
		if (!n.enabled) return true;
		bar_ = keys_ = true;
		barSel_ = (int)i;
		if (n.HasMenu()) OpenBarItem((int)i, true);
		else Choose(n);
		return true;
	}
	return false;
}

void Menu::OpenBarItem(int index, bool first)
{
	path_.clear();
	pending_ = -1; scrolling_ = 0; outline_ = false;
	bar_ = true;
	barSel_ = index;
	MenuNode& n = *root_->children[index];
	if (n.enabled && n.HasMenu()) {
		Level l;
		l.node = &n; l.from = index;
		if (first) { l.sel = Step(n, -1, 1); l.reveal = true; }
		path_.push_back(std::move(l));
	}
	Touch();
}

void Menu::OpenChild(size_t level, bool first)
{
	path_.resize(level + 1);
	pending_ = -1; scrolling_ = 0; outline_ = false;
	const int sel = path_[level].sel;
	if (sel >= 0) {
		MenuNode& n = *path_[level].node->children[sel];
		if (n.enabled && n.HasMenu()) {
			Level l;
			l.node = &n; l.from = sel;
			if (first) { l.sel = Step(n, -1, 1); l.reveal = true; }
			path_.push_back(std::move(l));
		}
	}
	Touch();
}

void Menu::Choose(MenuNode& node)
{
	if (!node.enabled || node.Separator() || node.HasMenu()) return;
	Close();
	if (onChoose) onChoose(node);
}

// 開いている下の段に合わせて、上の段の選択を戻す
void Menu::Restore(size_t upto)
{
	for (size_t i = 0; i < upto && i + 1 < path_.size(); i++)
		if (path_[i].sel != path_[i + 1].from) { path_[i].sel = path_[i + 1].from; Touch(); }
}

// マウスで待っている途中にキーが来たら、待たずに今の選択に揃える
void Menu::Settle()
{
	if (pending_ >= 0 && pending_ < (int)path_.size()) path_.resize(pending_ + 1);
	pending_ = -1;
	scrolling_ = 0;
}

int Menu::Step(const MenuNode& node, int from, int d) const
{
	const int n = (int)node.children.size();
	if (from < 0 && d < 0) from = n;
	for (int k = 1; k <= n; k++) {
		const int i = ((from + d * k) % n + n) % n;
		if (Selectable(*node.children[i])) return i;
	}
	return -1;
}

//---------------------------------------------------------------------------
// キー
//---------------------------------------------------------------------------
void Menu::Activate()
{
	if (path_.empty()) {
		if (barSel_ < 0) return;
		MenuNode& n = *root_->children[barSel_];
		if (n.HasMenu()) OpenBarItem(barSel_, true);
		else Choose(n);
		return;
	}
	Level& l = path_.back();
	if (l.sel < 0) return;
	MenuNode& n = *l.node->children[l.sel];
	if (n.HasMenu()) OpenChild(path_.size() - 1, true);
	else Choose(n);
}

void Menu::OnKey(Key key)
{
	if (!Active()) return;
	Settle();
	keys_ = true;
	Touch();
	if (path_.empty()) {
		switch (key) {
		case Key::Left: case Key::Prev: barSel_ = Step(*root_, barSel_, -1); break;
		case Key::Right: case Key::Next: barSel_ = Step(*root_, barSel_, 1); break;
		case Key::Up: case Key::Down: if (barSel_ >= 0 && root_->children[barSel_]->HasMenu()) OpenBarItem(barSel_, true); break;
		case Key::Ok: Activate(); break;
		case Key::Back: Close(); break;
		default: break;
		}
		return;
	}
	Level& l = path_.back();
	auto select = [&](int index) { l.sel = index; l.reveal = outline_ = true; };
	switch (key) {
	case Key::Up: case Key::Prev: select(Step(*l.node, l.sel, -1)); break;
	case Key::Down: case Key::Next: select(Step(*l.node, l.sel, 1)); break;
	case Key::Home: case Key::PageUp: select(Step(*l.node, -1, 1)); break;
	case Key::End: case Key::PageDown: select(Step(*l.node, -1, -1)); break;
	case Key::Right:
		if (l.sel >= 0 && l.node->children[l.sel]->HasMenu() && l.node->children[l.sel]->enabled) OpenChild(path_.size() - 1, true);
		else if (!popup_) OpenBarItem(Step(*root_, barSel_, 1), true);
		break;
	case Key::Left:
		if (path_.size() > 1) { path_.pop_back(); outline_ = true; }
		else if (!popup_) OpenBarItem(Step(*root_, barSel_, -1), true);
		break;
	case Key::Ok: Activate(); break;
	case Key::Back:
		if (path_.size() > 1) { path_.pop_back(); outline_ = true; }
		else if (popup_) Close();
		else path_.clear();   // バーに戻る
		break;
	default: break;
	}
}

void Menu::Letter(const std::string& raw)
{
	if (!Active()) return;
	Settle();
	const std::string ch = Lower(raw);
	const MenuNode& list = path_.empty() ? *root_ : *path_.back().node;
	int& sel = path_.empty() ? barSel_ : path_.back().sel;
	const int n = (int)list.children.size();
	int found = -1, count = 0;
	for (int k = 1; k <= n; k++) {
		const int i = ((sel + k) % n + n) % n;
		if (!Selectable(*list.children[i]) || !Answers(*list.children[i], ch)) continue;
		if (found < 0) found = i;
		count++;
	}
	if (found < 0) return;
	keys_ = true;
	sel = found;
	if (!path_.empty()) path_.back().reveal = outline_ = true;
	Touch();
	if (count == 1) Activate();   // 同じキーの項目が複数あれば、順に移るだけ
}

//---------------------------------------------------------------------------
// マウス
//---------------------------------------------------------------------------
int Menu::BarAt(int x, int y) const
{
	if (!BarShown()) return -1;
	for (const BarItem& b : barItems_) if (b.area.Has(x, y)) return b.index;
	return -1;
}

// index: 行の番号。区切り線や余白は -1、送りの帯は -2 (上) / -3 (下)
bool Menu::Hit(int x, int y, int& level, int& index) const
{
	for (size_t i = path_.size(); i-- > 0;) {
		const Level& l = path_[i];
		if (!l.area.Has(x, y)) continue;
		level = (int)i; index = -1;
		if (l.arrow) {
			if (y < l.area.y + l.arrow) { index = -2; return true; }
			if (y >= l.area.y + l.area.h - l.arrow) { index = -3; return true; }
		}
		const int in = y - l.area.y - l.arrow + l.scroll;
		for (const Row& r : l.rows)
			if (in >= r.y && in < r.y + r.h && r.index < (int)l.node->children.size() && !l.node->children[r.index]->Separator()) index = r.index;
		return true;
	}
	return false;
}

bool Menu::Move(int x, int y)
{
	int level, index;
	scrolling_ = 0;
	if (Hit(x, y, level, index)) {
		armed_ = true;
		if (index <= -2) { scrolling_ = index == -2 ? -1 : 1; return true; }
		Restore(level);
		Level& l = path_[level];
		if (index == l.sel && !outline_) return true;
		if (index < 0) {   // 区切り線の上。下の段が開いていれば、その親を示したまま
			const int keep = level + 1 < (int)path_.size() ? path_[level + 1].from : -1;
			if (l.sel != keep) { l.sel = keep; Touch(); }
			pending_ = -1;
			return true;
		}
		l.sel = index;
		outline_ = false;
		Touch();
		const bool open = level + 1 < (int)path_.size();
		if (open && path_[level + 1].from == index) pending_ = -1;
		else if (open || l.node->children[index]->HasMenu()) { pending_ = level; hoverAt_ = now_; }
		else pending_ = -1;
		return true;
	}
	const int at = popup_ ? -1 : BarAt(x, y);
	if (Active()) {
		pending_ = -1;
		if (at >= 0 && at != barSel_) { if (path_.empty()) { barSel_ = at; Touch(); } else OpenBarItem(at, false); }
		else if (!path_.empty()) {
			Restore(path_.size());
			if (path_.back().sel >= 0 && !outline_) { path_.back().sel = -1; Touch(); }
		}
		return true;
	}
	if (at != barHover_) { barHover_ = at; Touch(); }
	return BarShown() && look_.bar.Has(x, y);
}

void Menu::Leave()
{
	if (barHover_ >= 0) { barHover_ = -1; Touch(); }
	scrolling_ = 0;
}

bool Menu::Press(int x, int y)
{
	int level, index;
	if (Hit(x, y, level, index)) {
		Move(x, y);
		if (index >= 0 && path_[level].node->children[index]->HasMenu()
			&& !(level + 1 < (int)path_.size() && path_[level + 1].from == index)) OpenChild(level, false);
		return true;
	}
	const int at = popup_ ? -1 : BarAt(x, y);
	if (at >= 0) {
		if (!path_.empty() && barSel_ == at) { Close(); barHover_ = at; return true; }
		keys_ = false; armed_ = true;
		if (root_->children[at]->enabled) OpenBarItem(at, false);
		else Close();
		return true;
	}
	if (Active()) { Close(); return true; }   // 外を押したら閉じるだけ (ゲームへは渡さない)
	return BarShown() && look_.bar.Has(x, y);
}

void Menu::Release(int x, int y)
{
	int level, index;
	if (!armed_) return;
	if (Hit(x, y, level, index)) {
		if (index >= 0) Choose(*path_[level].node->children[index]);
		return;
	}
	const int at = popup_ ? -1 : BarAt(x, y);
	if (bar_ && path_.empty() && at >= 0 && at == barSel_) {
		MenuNode& n = *root_->children[at];
		if (!n.HasMenu()) Choose(n);
	}
}

void Menu::Wheel(int dy)
{
	if (path_.empty()) return;
	path_.back().scroll += dy;   // 範囲は Layout で収める
	Touch();
}

void Menu::Tick(uint64_t now)
{
	now_ = now;
	if (temporary_ && slide_ < 1) {
		if (!slideFrom_) slideFrom_ = now;
		slide_ = std::min(1.0f, (float)(now - slideFrom_) / (float)SlideTime);
		Touch();
	}
	if (pending_ >= 0 && now - hoverAt_ >= HoverDelay) {
		const int level = pending_;
		pending_ = -1;
		if (level < (int)path_.size()) OpenChild(level, false);
	}
	if (scrolling_ && now - scrollAt_ >= ScrollStep) {
		scrollAt_ = now;
		for (Level& l : path_) if (l.arrow && !l.rows.empty() && &l == &path_.back()) { l.scroll += scrolling_ * l.rows.front().h; Touch(); }
	}
}

//---------------------------------------------------------------------------
// 配置
//---------------------------------------------------------------------------
namespace {
int Px(float v, float s) { return (int)std::floor(v * s + 0.5f); }
int Hair(float s) { return std::max(1, (int)(s + 0.25f)); }
int BarRow(float s, int line) { return std::max(Px(19, s), line); }
int BarPad(float s) { return Px(7.3f, s); }
}

bool Menu::KnowsBar(float scale) const
{
	if (scale != barScale_) return false;
	if (root_) for (const MenuNode* n : root_->children)
		if (n->visible && !n->Separator() && !barWidth_.count(Parse(*n).text)) return false;
	return true;
}

int Menu::BarHeight(int width, float scale) const
{
	if (!root_ || !root_->visible || root_->children.empty()) return 0;
	const int rowH = BarRow(scale, barLine_), pad = BarPad(scale);
	int x = 0, y = 0;
	for (const MenuNode* n : root_->children) {
		if (!n->visible) continue;
		auto it = barWidth_.find(Parse(*n).text);
		const int w = n->Separator() ? pad : (it == barWidth_.end() ? 0 : it->second) + pad * 2;
		if (x > 0 && x + w > width) { x = 0; y += rowH; }
		x += w;
	}
	return RoundBar(y + rowH + 1);
}

void Menu::Layout(int W, int H, float s, bool, TextMeasure& m, Frame& out)
{
	auto P = [s](float v) { return Px(v, s); };
	const int hair = Hair(s);
	const int thin = std::max(1, (int)(s * 0.75f));
	const int lh = m.LineHeight(TextSmall);
	auto width = [&](const std::string& t) { return t.empty() ? 0 : m.Width(t, TextSmall, false); };
	auto label = [&](Group& g, int x, int y, int h, const Label& l, const char* color) {
		const int ty = y + (h - lh) / 2;
		Text(g, x, ty, width(l.text) + P(2), lh, l.text, color);
		if (keys_ && !l.mnemonic.empty()) {
			const int a = l.at ? width(l.text.substr(0, l.at)) - 1 : 0;
			Box(g, x + a, ty + lh - P(1.5f), width(l.text.substr(l.at, Next(l.text, l.at) - l.at)) - 1, thin, color);
		}
	};
	if (measureOnly_) {
		if (barScale_ != s) barWidth_.clear();
		barScale_ = s; barLine_ = lh;
		if (root_) for (const MenuNode* n : root_->children) { const std::string t = Parse(*n).text; if (!barWidth_.count(t)) barWidth_[t] = width(t); }
		out.bg = MenuBorder;
		return;
	}
	look_ = Look();
	look_.radius = P(4); look_.scale = s;
	out.bg = MenuBorder;
	barItems_.clear();

	// ---- バー。入りきらなければ折り返す
	if (BarShown()) {
		const int rowH = BarRow(s, lh), pad = BarPad(s);
		int x = 0, y = 0;
		for (size_t i = 0; i < root_->children.size(); i++) {
			const MenuNode& n = *root_->children[i];
			if (!n.visible) continue;
			const int w = n.Separator() ? pad : width(Parse(n).text) + pad * 2;
			if (x > 0 && x + w > W) { x = 0; y += rowH; }
			barItems_.push_back({ (int)i, { x, y, w, rowH } });
			x += w;
		}
		const int h = RoundBar(y + rowH + 1);   // 下の線は倍率に依らず 1 px (Windows と同じ)
		const float left = 1 - slide_;
		const int off = temporary_ ? -(int)(h * left * left * left + 0.5f) : 0;
		look_.bar = { 0, off, W, h };
		Group g;
		g.x = 0; g.y = off; g.w = W; g.h = h;
		Box(g, 0, 0, W, h, BarBg);
		Box(g, 0, h - 1, W, 1, BarLine);
		for (BarItem& b : barItems_) {
			const MenuNode& n = *root_->children[b.index];
			if (n.Separator()) continue;
			if (bar_ && b.index == barSel_) Box(g, b.area.x, b.area.y, b.area.w, b.area.h, path_.empty() ? BarHot : BarOpen);
			else if (!Active() && b.index == barHover_ && n.enabled) Box(g, b.area.x, b.area.y, b.area.w, b.area.h, BarHot);
			label(g, b.area.x + pad, b.area.y, b.area.h, Parse(n), n.enabled ? Ink : BarInkOff);
			b.area.y += off;
		}
		out.groups.push_back(std::move(g));
	}

	// ---- 一覧
	const int rowH = std::max(P(21), lh + 2), sepH = P(6.7f), edge = hair, inset = P(3.6f);
	const int textX = P(33.8f), rightPad = P(22), gap = P(22);
	for (size_t li = 0; li < path_.size(); li++) {
		Level& l = path_[li];
		l.rows.clear();
		int labels = 0, rights = 0, y = 0;
		for (size_t i = 0; i < l.node->children.size(); i++) {
			const MenuNode& n = *l.node->children[i];
			if (!n.visible) continue;
			const int h = n.Separator() ? sepH : rowH;
			l.rows.push_back({ (int)i, y, h });
			y += h;
			if (n.Separator()) continue;
			const Label lab = Parse(n);
			labels = std::max(labels, width(lab.text));
			rights = std::max(rights, width(lab.right));
		}
		l.content = y;
		const int frame = (edge + std::max(1, P(0.5f))) * 2;
		const int w = std::min(W, textX + labels + (rights ? gap + rights : 0) + rightPad);
		int h = l.content + frame, x = 0, top = 0;
		if (li == 0 && popup_) {
			x = px_; top = py_;
			if (align_ & AlignRight) x -= w; else if (align_ & AlignCenter) x -= w / 2;
			if (align_ & AlignBottom) top -= h; else if (align_ & AlignMiddle) top -= h / 2;
			if (top + h > H) top = top - h >= 0 && !(align_ & (AlignBottom | AlignMiddle)) ? top - h : H - h;
			top = std::max(0, top);
		} else if (li == 0) {
			for (const BarItem& b : barItems_) if (b.index == l.from) { x = b.area.x; top = b.area.y + b.area.h; }
		} else {
			const Level& up = path_[li - 1];
			x = up.area.x + up.area.w - P(3);
			if (x + w > W) x = up.area.x - w + P(3) >= 0 ? up.area.x - w + P(3) : W - w;
			for (const Row& r : up.rows) if (r.index == l.from) top = up.area.y + up.arrow + r.y - up.scroll - frame / 2;
			top = std::max(0, std::min(top, H - h));
		}
		x = std::max(0, std::min(x, W - w));
		h = std::min(h, H - top);
		l.area = { x, top, w, h };

		// 入りきらなければ、上下に送りの帯を出す
		l.arrow = l.content + frame > h ? P(12) : 0;
		const int half = frame / 2, view = h - frame - l.arrow * 2;
		const int most = std::max(0, l.content - std::max(1, view));
		if (l.reveal) for (const Row& r : l.rows) if (r.index == l.sel) {
			if (r.y < l.scroll) l.scroll = r.y;
			if (r.y + r.h > l.scroll + view) l.scroll = r.y + r.h - view;
		}
		l.reveal = false;
		l.scroll = std::max(0, std::min(most, l.scroll));

		look_.popups.push_back(l.area);
		Group back;
		back.x = x; back.y = top; back.w = w; back.h = h;
		Box(back, 0, 0, w, h, MenuBg, look_.radius, MenuBorder, edge);
		out.groups.push_back(std::move(back));
		Group g;
		g.x = x; g.y = top + half + l.arrow; g.w = w; g.h = std::max(1, view);
		const Area clip{ g.x, g.y, g.w, g.h };
		for (Row& r : l.rows) {
			const MenuNode& n = *l.node->children[r.index];
			const int ry = r.y - l.scroll;
			if (ry + r.h > 0 && ry < g.h) {
				if (n.Separator()) Box(g, P(7.5f), ry + r.h / 2 , w - P(15), thin, LineColor);
				else {
					const bool sel = r.index == l.sel;
					const int bx = edge + inset, bw = w - bx * 2;
					if (sel && outline_ && li + 1 == path_.size()) Box(g, bx, ry, bw, r.h, MenuBg, P(1.8f), Ink, thin);
					else if (sel) Box(g, bx, ry, bw, r.h, MenuHot, P(1.8f));
					const Label lab = Parse(n);
					const char* color = n.enabled ? Ink : InkOff;
					label(g, textX, ry, r.h, lab, color);
					const int rw = width(lab.right);
					Text(g, w - rightPad - rw, ry + (r.h - lh) / 2, rw + P(2), lh, lab.right, color);
					// 印は書体に頼らず線で描く
					const float cy = g.y + ry + r.h * 0.5f, cx = x + 14.6f * s, ax = x + w - 16 * s;
					Stroke t;
					t.clip = clip; t.color = n.enabled ? InkRgb : InkOffRgb; t.width = std::max(1.0f, 0.8f * s);
					if (n.checked && n.radio) { t.points = { { cx, cy } }; t.width = 3.6f * s; look_.strokes.push_back(t); }
					else if (n.checked) { t.points = { { cx - 3.2f * s, cy + 0.2f * s }, { cx - 1.0f * s, cy + 2.3f * s }, { cx + 3.4f * s, cy - 2.2f * s } }; look_.strokes.push_back(t); }
					if (n.HasMenu()) { t.width = std::max(1.0f, 0.8f * s); t.points = { { ax - 1.5f * s, cy - 3 * s }, { ax + 1.5f * s, cy }, { ax - 1.5f * s, cy + 3 * s } }; look_.strokes.push_back(t); }
				}
			}
			r.y += half;   // Hit は一覧の上端から数える
		}
		out.groups.push_back(std::move(g));
		if (l.arrow) {
			const float cx = x + w * 0.5f;
			for (int d = -1; d <= 1; d += 2) {
				const float cy = d < 0 ? top + half + l.arrow * 0.5f : top + h - half - l.arrow * 0.5f;
				const bool can = d < 0 ? l.scroll > 0 : l.scroll < most;
				Stroke t;
				t.clip = l.area; t.color = can ? InkRgb : InkOffRgb; t.width = std::max(1.0f, 0.8f * s);
				t.points = { { cx - 3 * s, cy - d * 1.5f * s }, { cx, cy + d * 1.5f * s }, { cx + 3 * s, cy - d * 1.5f * s } };
				look_.strokes.push_back(t);
			}
		}
	}
}

//---------------------------------------------------------------------------
// 合成。角の丸みと影があるので、切り抜きだけの Composer は使わない
//---------------------------------------------------------------------------
namespace {
// 角の丸い箱までの距離 (中は負)
float BoxDistance(const Area& a, float r, float x, float y)
{
	const float dx = std::fabs(x - (a.x + a.w * 0.5f)) - (a.w * 0.5f - r), dy = std::fabs(y - (a.y + a.h * 0.5f)) - (a.h * 0.5f - r);
	const float ox = std::max(dx, 0.0f), oy = std::max(dy, 0.0f);
	return std::sqrt(ox * ox + oy * oy) + std::min(std::max(dx, dy), 0.0f) - r;
}
// アルファを掛けた値どうしで、to の上へ rgb を a (0..1) の濃さで重ねる
void Over(uint32_t& to, uint32_t rgb, float a)
{
	const float k = 1 - a;
	uint32_t out = (uint32_t)((to >> 24) * k + 255 * a + 0.5f) << 24;
	for (int s = 0; s <= 16; s += 8) out |= (uint32_t)(((to >> s) & 255) * k + ((rgb >> s) & 255) * a + 0.5f) << s;
	to = out;
}
float SegmentDistance(float x, float y, std::pair<float, float> a, std::pair<float, float> b)
{
	const float vx = b.first - a.first, vy = b.second - a.second, len = vx * vx + vy * vy;
	const float t = len > 0 ? std::max(0.0f, std::min(1.0f, ((x - a.first) * vx + (y - a.second) * vy) / len)) : 0;
	return std::hypot(x - a.first - vx * t, y - a.second - vy * t);
}
const float ShadowReach = 9, ShadowDrop = 3, ShadowDepth = 0.14f;   // 100% のときの px と濃さ
}

Area Menu::Bounds(int width, int height) const
{
	int x0 = width, y0 = height, x1 = 0, y1 = 0;
	auto add = [&](const Area& a, int m) {
		if (a.w <= 0 || a.h <= 0) return;
		x0 = std::min(x0, a.x - m); y0 = std::min(y0, a.y - m); x1 = std::max(x1, a.x + a.w + m); y1 = std::max(y1, a.y + a.h + m);
	};
	add(look_.bar, 0);
	for (const Area& a : look_.popups) add(a, (int)std::ceil((ShadowReach + ShadowDrop) * look_.scale));
	x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(width, x1); y1 = std::min(height, y1);
	return x1 > x0 && y1 > y0 ? Area{ x0, y0, x1 - x0, y1 - y0 } : Area();
}

void Menu::Compose(const Screen& screen, const Area& all, uint32_t* to, Composer::Format format) const
{
	std::fill(to, to + (size_t)all.w * all.h, 0u);
	if (!screen.Pixels()) return;
	// f(画素, x, y) を、a と範囲の重なりで呼ぶ
	auto each = [&](const Area& a, auto f) {
		const int x0 = std::max(a.x, all.x), y0 = std::max(a.y, all.y), x1 = std::min(a.x + a.w, all.x + all.w), y1 = std::min(a.y + a.h, all.y + all.h);
		for (int y = y0; y < y1; y++)
			for (int x = x0; x < x1; x++) f(to[(size_t)all.w * (y - all.y) + (x - all.x)], x, y);
	};
	auto source = [&](int x, int y) {
		const uint8_t* p = screen.Pixels() + screen.Stride() * y + (size_t)x * 4;
		return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
	};
	each(look_.bar, [&](uint32_t& d, int x, int y) { d = 0xff000000u | source(x, y); });
	const float radius = (float)look_.radius, reach = ShadowReach * look_.scale;
	for (const Area& a : look_.popups) {
		const int m = (int)std::ceil((ShadowReach + ShadowDrop) * look_.scale);
		Area cast = a;
		cast.y += (int)(ShadowDrop * look_.scale);
		each({ a.x - m, a.y - m, a.w + m * 2, a.h + m * 2 }, [&](uint32_t& d, int x, int y) {
			const float in = std::max(0.0f, std::min(1.0f, 0.5f - BoxDistance(a, radius, x + 0.5f, y + 0.5f)));
			if (in < 1 && !look_.bar.Has(x, y)) {
				const float k = 1 - std::max(0.0f, BoxDistance(cast, radius, x + 0.5f, y + 0.5f)) / reach;
				if (k > 0) Over(d, 0, ShadowDepth * k * k);
			}
			if (in > 0) Over(d, source(x, y), in);
		});
	}
	for (const Stroke& t : look_.strokes) {
		// 手前の一覧に隠れる線は描かない
		size_t owner = 0;
		for (size_t i = 0; i < look_.popups.size(); i++) if (t.clip.x == look_.popups[i].x && t.clip.w == look_.popups[i].w && t.clip.y >= look_.popups[i].y && t.clip.y < look_.popups[i].y + look_.popups[i].h) owner = i;
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
		for (const auto& p : t.points) { x0 = std::min(x0, p.first); y0 = std::min(y0, p.second); x1 = std::max(x1, p.first); y1 = std::max(y1, p.second); }
		const int m = (int)std::ceil(t.width) + 1;
		each({ (int)x0 - m, (int)y0 - m, (int)(x1 - x0) + m * 2 + 1, (int)(y1 - y0) + m * 2 + 1 }, [&](uint32_t& d, int x, int y) {
			if (!t.clip.Has(x, y)) return;
			for (size_t i = owner + 1; i < look_.popups.size(); i++) if (look_.popups[i].Has(x, y)) return;
			float far = 1e9f;
			for (size_t i = 0; i < t.points.size(); i++) far = std::min(far, SegmentDistance(x + 0.5f, y + 0.5f, t.points[i], t.points[std::min(i + 1, t.points.size() - 1)]));
			const float a = std::max(0.0f, std::min(1.0f, t.width * 0.5f + 0.5f - far));
			if (a > 0) Over(d, t.color, a);
		});
	}
	if (format == Composer::Format::Rgba) {
		uint8_t* p = reinterpret_cast<uint8_t*>(to);
		for (size_t i = 0, n = (size_t)all.w * all.h; i < n; i++, p += 4) {
			const uint32_t c = to[i];
			p[0] = (uint8_t)(c >> 16); p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)c; p[3] = (uint8_t)(c >> 24);
		}
	}
}

//---------------------------------------------------------------------------
// 読み上げ。バーと、開いている一覧だけを出す (閉じている一覧は、開くまで無いもの。OS のメニューと同じ)
//---------------------------------------------------------------------------
namespace {
enum : a11y::node_id { RootNode = 1 };   // 項目の番号は 1 から (MenuNode::id)
a11y::node_id ItemNode(const MenuNode& n) { return (a11y::node_id)n.id * 4 + 1; }
a11y::node_id ListNode(const MenuNode& n) { return (a11y::node_id)n.id * 4 + 2; }

std::string Spoken(const MenuNode& n) { return MenuCaption(n, nullptr); }

// 確認用 (Agent) に指す名前。"menu:ファイル/開く"
std::string PathOf(const MenuNode& n, const MenuNode* top)
{
	std::string s;
	for (const MenuNode* p = &n; p && p != top; p = p->parent) s = s.empty() ? Spoken(*p) : Spoken(*p) + "/" + s;
	return "menu:" + s;
}
}

bool Menu::A11yTree(a11y::snapshot& out) const
{
	if (!Shown()) return false;
	const MenuNode* top = popup_ ? path_.front().node : root_;
	std::vector<a11y::node> all(1);   // 0 = 根。親子は番号でつなぐので、順は問わない
	all[0].id = out.root = RootNode;
	all[0].role = a11y::role::generic;

	auto rect = [](int x0, int y0, int x1, int y1) { return a11y::rect{ (float)x0, (float)y0, (float)std::max(x0, x1), (float)std::max(y0, y1) }; };
	auto item = [&](const MenuNode& n, bool selected, bool opened, bool movable) {
		a11y::node o;
		const Label l = Parse(n);
		o.id = ItemNode(n);
		o.role = n.radio ? a11y::role::menu_item_radio : n.checked ? a11y::role::menu_item_check_box : a11y::role::menu_item;
		o.name = Spoken(n);
		o.shortcut = l.right;
		o.access_key = l.mnemonic;
		for (char& c : o.access_key) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
		o.debug_id = PathOf(n, top);
		if (n.checked) o.states |= a11y::state::checked;
		if (n.HasMenu()) o.states |= a11y::state::has_popup;
		if (opened) { o.states |= a11y::state::expanded; o.children.push_back(ListNode(n)); }
		if (selected) o.states |= a11y::state::selected;
		if (movable) { o.states |= a11y::state::focusable; o.actions |= a11y::bit(a11y::action::focus); }
		if (n.enabled) o.actions |= a11y::bit(a11y::action::click);
		else o.states |= a11y::state::disabled;
		return o;
	};

	if (BarShown() && !popup_) {   // ポップアップの間、バーは操作できない
		a11y::node bar;
		bar.id = ListNode(*root_);
		bar.role = a11y::role::menu_bar;
		bar.bounds = rect(look_.bar.x, look_.bar.y, look_.bar.x + look_.bar.w, look_.bar.y + look_.bar.h);
		for (size_t i = 0; i < root_->children.size(); i++) {
			const MenuNode& n = *root_->children[i];
			if (!Selectable(n)) continue;
			// 選んでいない間は、読む位置を合わせただけで選び始めないように、移る操作を出さない
			a11y::node o = item(n, bar_ && barSel_ == (int)i, !path_.empty() && path_[0].from == (int)i, bar_);
			for (const BarItem& b : barItems_) if (b.index == (int)i) o.bounds = rect(b.area.x, b.area.y, b.area.x + b.area.w, b.area.y + b.area.h);
			bar.children.push_back(o.id);
			all.push_back(std::move(o));
		}
		all[0].children.push_back(bar.id);
		all.push_back(std::move(bar));
		if (bar_ && barSel_ >= 0) out.focus = ItemNode(*root_->children[barSel_]);
	}
	for (size_t li = 0; li < path_.size(); li++) {
		const Level& l = path_[li];
		a11y::node list;
		list.id = ListNode(*l.node);
		list.role = a11y::role::menu;
		list.name = li == 0 && popup_ ? std::string() : Spoken(*l.node);
		list.states = a11y::state::focusable;
		list.bounds = rect(l.area.x, l.area.y, l.area.x + l.area.w, l.area.y + l.area.h);
		const int y0 = l.area.y + l.arrow, y1 = l.area.y + l.area.h - l.arrow;
		for (size_t i = 0; i < l.node->children.size(); i++) {
			const MenuNode& n = *l.node->children[i];
			if (!Selectable(n)) continue;
			a11y::node o = item(n, l.sel == (int)i, li + 1 < path_.size() && path_[li + 1].from == (int)i, true);
			for (const Row& r : l.rows) if (r.index == (int)i) {
				const int y = y0 + r.y - l.scroll;
				if (y < y1 && y + r.h > y0) o.bounds = rect(l.area.x, std::max(y, y0), l.area.x + l.area.w, std::min(y + r.h, y1));   // 送らないと見えない行は、位置なし
			}
			list.children.push_back(o.id);
			all.push_back(std::move(o));
		}
		if (li == 0 && popup_) all[0].children.push_back(list.id);
		// 何も選んでいなければ、親の項目のまま。ポップアップには親が無いので、一覧そのもの
		if (l.sel >= 0) out.focus = ItemNode(*l.node->children[l.sel]);
		else if (li == 0 && popup_) out.focus = list.id;
		all.push_back(std::move(list));
	}

	auto empty = [](const a11y::rect& r) { return r.right <= r.left || r.bottom <= r.top; };
	for (size_t i = 1; i < all.size(); i++) {
		const a11y::rect& b = all[i].bounds;
		a11y::rect& r = all[0].bounds;
		if (empty(b)) continue;
		if (empty(r)) r = b;
		else r = { std::min(r.left, b.left), std::min(r.top, b.top), std::max(r.right, b.right), std::max(r.bottom, b.bottom) };
	}

	// 根から順に並べる
	std::map<a11y::node_id, a11y::node*> byId;
	for (a11y::node& n : all) byId[n.id] = &n;
	std::vector<a11y::node_id> next{ RootNode };
	while (!next.empty()) {
		a11y::node& n = *byId[next.back()];
		next.pop_back();
		next.insert(next.end(), n.children.rbegin(), n.children.rend());
		if (n.id == out.focus) n.states |= a11y::state::focused;
		out.nodes.push_back(std::move(n));
	}
	return true;
}

void Menu::A11yPerform(a11y::node_id id, a11y::action act)
{
	const bool click = act == a11y::action::click;
	if (!click && act != a11y::action::focus) return;
	// 届くまでに一覧が変わっていることがあるので、今あるものから探す
	for (size_t li = path_.size(); li-- > 0;) {
		for (size_t i = 0; i < path_[li].node->children.size(); i++) {
			MenuNode& n = *path_[li].node->children[i];
			if (ItemNode(n) != id || !Selectable(n)) continue;
			if (click && !n.enabled) return;
			const bool opened = li + 1 < path_.size() && path_[li + 1].from == (int)i;
			Settle();
			// 押す・閉じるの前にも、移る操作が届く。開いている一覧は閉じずに、親の項目を指す
			const bool keep = !click && opened;
			path_.resize(li + (keep ? 2 : 1));
			if (keep) path_[li + 1].sel = -1;
			path_[li].sel = (int)i;
			path_[li].reveal = outline_ = keys_ = true;
			Touch();
			if (click && n.HasMenu()) { if (!opened) OpenChild(li, true); }
			else if (click) Choose(n);
			return;
		}
	}
	if (!BarShown() || popup_) return;
	for (size_t i = 0; i < root_->children.size(); i++) {
		MenuNode& n = *root_->children[i];
		if (ItemNode(n) != id || !Selectable(n)) continue;
		if (click ? !n.enabled : !bar_) return;
		const bool opened = !path_.empty() && path_[0].from == (int)i;
		if (click && !n.HasMenu()) { Choose(n); return; }
		Settle();
		if (!click && opened) { path_.resize(1); path_[0].sel = -1; }
		else path_.clear();
		bar_ = keys_ = true;
		barSel_ = (int)i;
		Touch();
		if (click && !opened) OpenBarItem((int)i, true);
		return;
	}
}

//---------------------------------------------------------------------------
// キーの割り当てと、上端から引く動作
//---------------------------------------------------------------------------
MenuNode* FindMenuShortcut(MenuNode& top, int key, int mods)
{
	if (!key) return nullptr;
	if (top.key == key && top.mods == mods) return &top;
	for (MenuNode* c : top.children) if (MenuNode* n = FindMenuShortcut(*c, key, mods)) return n;
	return nullptr;
}

void CheckMenuNode(MenuNode& node, bool checked)
{
	node.checked = checked;
	if (!checked || !node.radio || !node.parent) return;
	for (MenuNode* o : node.parent->children) if (o != &node && o->radio && o->group == node.group) o->checked = false;
}

MenuKeys::Result MenuKeys::Down(Menu& menu, const Press& p)
{
	const bool active = menu.Active();
	const Result held = active ? Result::Took : Result::Pass;
	if (p.kind == Kind::Modifier) { altAlone_ = false; return held; }
	if (p.kind == Kind::Alt) {
		if (!p.repeat) altAlone_ = true;
		return held;
	}
	altAlone_ = false;
	const int mods = p.mods & (Shift | Alt | Ctrl | Super);
	MenuNode* root = menu.Root();
	const bool barCall = root && !root->children.empty() && barKey && p.key == barKey && !mods;
	if (!active) {
		if (MenuNode* n = root ? FindMenuShortcut(*root, p.key, mods) : nullptr) {
			if (onShortcut && !p.repeat) onShortcut(*n);
			return Result::Shortcut;
		}
		if (barCall) {
			if (!p.repeat) menu.EnterBar(true);
			return Result::Took;
		}
		if (!menu.BarShown()) return Result::Pass;
		if (p.kind == Kind::F10 && !mods) {
			if (!p.repeat) menu.EnterBar(false);
			return Result::Took;
		}
		if (mods == Alt && !p.letter.empty() && menu.OpenMnemonic(p.letter)) return Result::Took;
		return Result::Pass;
	}
	if (barCall || p.kind == Kind::F10) {   // もう一度押したら閉じる
		if (!p.repeat) menu.Close();
		return Result::Took;
	}
	if (p.kind == Kind::Move) {
		// 押しっぱなしで開いた一覧を、そのまま決定・取り消ししない
		if (!p.repeat || (p.move != Key::Ok && p.move != Key::Back)) menu.OnKey(p.move);
	} else if (!p.repeat && !p.letter.empty()) menu.Letter(p.letter);
	return Result::Took;
}

bool MenuKeys::AltUp(Menu& menu)
{
	const bool alone = altAlone_;
	altAlone_ = false;
	if (menu.Active()) { if (alone) menu.Close(); return true; }
	if (!alone || !menu.BarShown()) return false;
	menu.EnterBar(false);
	return true;
}

bool MenuPull::AtEdge(const Menu& menu, int y, float scale)
{
	const MenuNode* root = menu.Root();
	return root && !root->children.empty() && !menu.BarShown() && !menu.Active() && y < (int)(32 * scale);
}

MenuPull::Step MenuPull::Move(int x, int y, float scale, uint64_t now)
{
	const float reach = 24 * scale, dx = std::fabs((float)(x - x_)), dy = (float)(y - y_);
	if (dy >= reach && dy >= dx) return Step::Open;
	if (dx >= reach || dy <= -reach) return Step::GiveBack;
	if (y - from_ >= 4 * scale) { from_ = y; at_ = now; }   // 下へ動いている間は待ち直す (ゆっくり引いても出るように)
	return Step::Wait;
}

} } // namespace kzpocket::dialog
