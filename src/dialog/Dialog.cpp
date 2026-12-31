//---------------------------------------------------------------------------
//!@file 定義から組み立てる入力画面 (Dialog.h)
//---------------------------------------------------------------------------
#include "kzpocket/dialog/Dialog.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace kzpocket { namespace dialog {

namespace {

// ---- 定義の読み取り
bool Get(const Value& v, const char* name, Value& out)
{
	const Value* r = v.Get(name);
	if (r) out = *r;
	return r != nullptr;
}
std::string Str(const Value& v, const char* name, const char* def = "")
{
	const Value* r = v.Get(name);
	if (!r) return def;
	std::string s = r->Text();
	s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
	return s;
}
double Num(const Value& v, const char* name, double def)
{
	const Value* r = v.Get(name);
	return r && !r->IsObject() ? r->Number() : def;
}
bool Flag(const Value& v, const char* name, bool def = false)
{
	const Value* r = v.Get(name);
	return r ? r->Truthy() : def;
}
std::vector<Value> List(const Value& v, const char* name)
{
	const Value* r = v.Get(name);
	return r ? r->Items() : std::vector<Value>();
}

size_t NextChar(const std::string& s, size_t p)
{
	if (p < s.size()) p++;
	while (p < s.size() && ((unsigned char)s[p] & 0xc0) == 0x80) p++;
	return p;
}
size_t PrevChar(const std::string& s, size_t p)
{
	if (p > 0) p--;
	while (p > 0 && ((unsigned char)s[p] & 0xc0) == 0x80) p--;
	return p;
}
size_t LineStart(const std::string& s, size_t p) { size_t n = p ? s.rfind('\n', p - 1) : std::string::npos; return n == std::string::npos ? 0 : n + 1; }
size_t LineEnd(const std::string& s, size_t p) { size_t n = s.find('\n', p); return n == std::string::npos ? s.size() : n; }
bool Truthy(const std::string& s) { return !s.empty() && s != "0" && s != "false"; }

} // anonymous

//---------------------------------------------------------------------------
enum class Kind { VTile, HTile, Margin, Align, HSize, VSize, Group, Scroller, Space,
	Label, TextBox, Button, Check, Radio, Input, Slider, Menu, Cycle, List, Progress, Image };

struct Dialog::Node {
	Kind kind = Kind::VTile;
	std::string id, text, textVar, valueVar, enabledVar, placeholder;
	std::vector<std::unique_ptr<Node>> children;
	Node* parent = nullptr;
	float size = 0, gap = 0;        // 幅・高さ・余白 (100% での px)
	float tall = 0;                 // 絵の高さ
	int textSize = TextNormal;
	bool bold = false, close = false, def = false, enabled = true, initialFocus = false;
	std::string color;
	int serial = 0;
	// 読み上げの上書き ("a11y")
	struct { std::string name, description, role, live, valueVar; bool hidden = false; } a11y;
	// 値
	bool on = false;
	std::string value;              // 入力欄
	size_t caret = 0, anchor = 0;   // この間が選んでいる範囲。同じなら選んでいない
	int lines = 1, maxChars = 0, firstX = 0;
	bool showEnd = false;           // 焦点が無いとき、入りきらない文字の末尾のほうを見せる (パスなど)
	bool readOnly = false;          // 選んで写せるが、変えられない
	bool showCaret = false;         // 焦点が無くてもカーソルを出す (画面のキーボードの打ち込み先)
	double pos = 0, min = 0, max = 1, step = 0;
	std::vector<std::string> options;
	int optionsSerial = 0;          // 選択肢を差し替えるたびに増える
	int selected = 0;
	enum { None, Center, Near } reveal = None;   // 次に置いたとき、選んでいる行を見せる (真ん中へ / 見えるところまで)
	bool alignTop = false;          // 横並びの中身を上端で揃える (省略時は中央)
	// 複数選べる一覧。selected は «今いる行» で、選んでいるかは chosen
	bool multi = false;
	std::vector<char> chosen;
	int from = -1;                  // 範囲を選ぶときの起点
	std::string doubleId;           // 行を続けて 2 回押したときに伝える名前
	bool doubleClick = false;       // 行を続けて 2 回押すと、既定のボタンを押したことにする
	// 一覧の行をスクリプトが描く
	struct Mask { std::vector<uint8_t> alpha; int serial = 0; };   // alpha が空 = 文字のまま出す
	bool drawItems = false;
	int rowSize = 0, maskW = 0, maskH = 0;
	std::map<int, Mask> masks;
	// 絵。元の大きさと、置いた大きさに縮めたもの
	struct { int w = 0, h = 0, serial = 0; std::vector<uint32_t> pixels; } image, fitted;
	// 折り返した行の控え (長い文を、描くたびに折り返さない)
	struct { std::string text; int width = -1, lh = 0; std::vector<std::string> lines; } mutable wrap;
	struct { std::string text; int width = -1, lh = 0; } mutable natural;
	// 置いた結果
	Area rect, clip;
	Scroll scroll;
	int row = 1;

	bool Selecting() const { return caret != anchor; }
	void MoveTo(size_t to, bool extend) { caret = to; if (!extend) anchor = to; }
	bool EraseSelection()
	{
		if (!Selecting()) return false;
		size_t a = std::min(caret, anchor), b = std::max(caret, anchor);
		value.erase(a, b - a);
		caret = anchor = a;
		return true;
	}

	bool Focusable() const { return enabled && (kind == Kind::Button || kind == Kind::Check || kind == Kind::Radio || kind == Kind::Input
		|| kind == Kind::Slider || kind == Kind::Menu || kind == Kind::Cycle || kind == Kind::List); }
	bool Flexible() const
	{
		switch (kind) {
		case Kind::Input: case Kind::Slider: case Kind::TextBox: case Kind::List: case Kind::Progress: return true;
		case Kind::Space: return size <= 0;
		case Kind::VTile: case Kind::HTile: case Kind::Margin: case Kind::Group: case Kind::VSize: case Kind::Scroller:
			for (const auto& c : children) if (c->Flexible()) return true;
			return false;
		default: return false;
		}
	}
};

//---------------------------------------------------------------------------
Dialog::Dialog(const Value& def, DialogHost host) : host_(std::move(host)), alive_(std::make_shared<int>(0))
{
	static std::atomic<int> count{ 0 };   // 読み上げの番号が、ほかの画面と重ならないように
	serial_ = ++count;
	title_ = Str(def, "title");
	std::vector<Value> size = List(def, "size");
	if (size.size() >= 2) { width_ = size[0].Int(); height_ = size[1].Int(); }
	std::vector<Value> bg = List(def, "background");
	if (bg.size() >= 3) dark_ = bg[0].Number() * 0.3 + bg[1].Number() * 0.6 + bg[2].Number() * 0.1 < 128;
	dark_ = Flag(def, "dark", dark_);
	dim_ = Flag(def, "dim", true);
	const std::string halign = Str(def, "halign"), valign = Str(def, "valign");
	halign_ = halign == "left" ? -1 : halign == "right" ? 1 : 0;
	valign_ = valign == "top" ? -1 : valign == "bottom" ? 1 : 0;
	Value content;
	if (!Get(def, "content", content)) throw DialogError("PocketDialog: 'content' is required");
	// 全体を 1 つの送り枠に入れる。小さな窓で入りきらなくても、下のボタンまで届くように
	root_.reset(new Node);
	root_->kind = Kind::Scroller;
	root_->children.push_back(Parse(content));
	root_->children[0]->parent = root_.get();
	Collect(*root_);
	for (size_t i = 0; i < order_.size(); i++) if (order_[i]->initialFocus) { focus_ = (int)i; break; }
	if (focus_ < 0 && !order_.empty()) focus_ = 0;
	showFocus_ = focus_ >= 0 && order_[focus_]->initialFocus;
}
Dialog::~Dialog() { CloseChild(); }

void Dialog::Close(const std::string& action)
{
	if (done_) return;
	done_ = true;
	action_ = action;
	CloseChild();
}

// 上に出しているキーボードも取り消す
void Dialog::CloseChild()
{
	std::shared_ptr<Dialog> child = child_.lock();
	child_.reset();
	if (child) child->Close(std::string());
}

uint32_t Dialog::Now() const
{
	if (host_.clock) return host_.clock();
	return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::unique_ptr<Dialog::Node> Dialog::Parse(const Value& v)
{
	static const struct { const char* name; Kind kind; } kinds[] = {
		{ "vtile", Kind::VTile }, { "htile", Kind::HTile }, { "margin", Kind::Margin }, { "align_center", Kind::Align },
		{ "hsize", Kind::HSize }, { "vsize", Kind::VSize }, { "group", Kind::Group }, { "scroller", Kind::Scroller },
		{ "spacer", Kind::Space }, { "hspacer", Kind::Space }, { "vspacer", Kind::Space },
		{ "label", Kind::Label }, { "text_box", Kind::TextBox }, { "button", Kind::Button },
		{ "checkbox", Kind::Check }, { "check_box", Kind::Check }, { "slide_switch", Kind::Check }, { "radio_button", Kind::Radio },
		{ "input_box", Kind::Input }, { "slider", Kind::Slider }, { "slider_with_range", Kind::Slider },
		{ "selection_menu", Kind::Menu }, { "cycle_picker", Kind::Cycle }, { "framed_cycle_picker", Kind::Cycle },
		{ "select_list", Kind::List }, { "progress_bar", Kind::Progress }, { "image", Kind::Image },
	};
	std::string type = Str(v, "type");
	std::unique_ptr<Node> n(new Node);
	bool known = false;
	for (const auto& k : kinds) if (type == k.name) { n->kind = k.kind; known = true; break; }
	if (!known) throw DialogError("PocketDialog: unknown widget type '" + type + "'");

	n->serial = ++nodes_;
	n->id = Str(v, "id");
	Value a11y;
	if (Get(v, "a11y", a11y)) {   // ElementsDialog と同じ形。文字だけなら名前
		if (!a11y.IsObject()) n->a11y.name = a11y.Text();
		else {
			n->a11y.name = Str(a11y, "label");
			n->a11y.description = Str(a11y, "description");
			n->a11y.role = Str(a11y, "role");
			n->a11y.live = Str(a11y, "live");
			n->a11y.valueVar = Str(a11y, "value_var");
			n->a11y.hidden = Flag(a11y, "hidden");
		}
	}
	n->text = Str(v, n->kind == Kind::Group ? "title" : "text");
	n->textVar = Str(v, "text_var");
	n->valueVar = Str(v, "value_var");
	if (!n->textVar.empty()) vars_.emplace(n->textVar, n->text);
	n->enabled = Flag(v, "enabled", true);
	n->enabledVar = Str(v, "enabled_var");
	if (!n->enabledVar.empty()) n->enabled = Truthy(vars_.emplace(n->enabledVar, n->enabled ? "1" : "0").first->second);
	n->initialFocus = Flag(v, "initial_focus");
	n->close = Flag(v, "close_on_click");
	n->def = Flag(v, "primary");
	n->bold = Flag(v, "bold");
	double ts = Num(v, "size_scale", 1);
	n->textSize = ts >= 1.1 ? TextLarge : ts < 0.95 ? TextSmall : TextNormal;
	std::vector<Value> color = List(v, "color");
	if (color.size() >= 3) {
		char tmp[16];
		snprintf(tmp, sizeof(tmp), "#%02x%02x%02x", color[0].Int() & 255, color[1].Int() & 255, color[2].Int() & 255);
		n->color = tmp;
	}
	n->gap = (float)Num(v, "gap", 8);
	n->alignTop = Str(v, "align") == "top";
	const bool vertical = type == "vsize" || type == "vspacer" || n->kind == Kind::Scroller || n->kind == Kind::List;
	n->size = (float)Num(v, n->kind == Kind::Margin ? "padding" : vertical ? "height" : "width", n->kind == Kind::Margin ? 12 : 0);

	switch (n->kind) {
	case Kind::Check:
		n->on = Flag(v, "value", Flag(v, "initial"));
		if (!n->valueVar.empty()) vars_.emplace(n->valueVar, n->on ? "1" : "0");
		break;
	case Kind::Radio:
		n->on = Flag(v, "selected", Flag(v, "initial"));
		if (!n->valueVar.empty()) vars_.emplace(n->valueVar, n->on ? "1" : "0");
		break;
	case Kind::Image: {
		n->tall = (float)Num(v, "height", n->size);
		Value layer;
		if (Get(v, "layer", layer)) {
			if (!layer.Image()) throw DialogError("PocketDialog: an image needs a Layer with a main image");
			n->image.w = layer.Image()->w; n->image.h = layer.Image()->h; n->image.pixels = layer.Image()->pixels;
		}
		n->image.serial = ++maskSerial_;
		break;
	}
	case Kind::Input:
		n->value = Str(v, "text", Str(v, "value", Str(v, "initial").c_str()).c_str());
		n->placeholder = Str(v, "placeholder");
		n->showEnd = Flag(v, "show_end");
		n->readOnly = Flag(v, "read_only");
		n->lines = std::max(1, (int)Num(v, "lines", 1));
		n->maxChars = (int)Num(v, "max_chars", Num(v, "maxlength", 0));
		if (n->lines == 1) std::replace(n->value.begin(), n->value.end(), '\n', ' ');
		n->caret = n->value.size();
		n->anchor = Flag(v, "select_all") ? 0 : n->caret;
		if (!n->valueVar.empty()) vars_.emplace(n->valueVar, n->value);
		break;
	case Kind::Slider: case Kind::Progress:
		n->min = Num(v, "min", 0);
		n->max = Num(v, "max", 1);
		if (!(n->max > n->min)) n->max = n->min + 1;
		n->step = Num(v, "step", 0);
		n->pos = std::max(n->min, std::min(n->max, Num(v, "initial", n->kind == Kind::Slider ? (n->min + n->max) / 2 : n->min)));
		if (n->kind == Kind::Slider && !n->valueVar.empty()) {
			std::string& var = vars_[n->valueVar];   // 前にある label が、空で作っていることがある
			if (var.empty()) var = VarText(*n);
		}
		break;
	case Kind::Menu: case Kind::Cycle: case Kind::List:
		for (const auto& o : List(v, "options")) n->options.push_back(o.Text());
		if (n->options.empty() && n->kind != Kind::List) throw DialogError("PocketDialog: '" + type + "' needs 'options'");
		n->selected = (int)Num(v, "selected", Num(v, "initial", n->kind == Kind::List ? -1 : 0));
		n->selected = std::max(n->kind == Kind::List ? -1 : 0, std::min((int)n->options.size() - 1, n->selected));
		n->reveal = n->selected >= 0 ? Node::Center : Node::None;
		{
			Value dbl;   // 文字なら、既定のボタンの代わりにその名前を伝える
			if (Get(v, "double_click", dbl) && dbl.GetType() == Value::Type::String) n->doubleId = dbl.Text();
		}
		n->doubleClick = !n->doubleId.empty() || Flag(v, "double_click");
		n->multi = n->kind == Kind::List && Flag(v, "multi_select");
		if (n->multi) {
			n->chosen.assign(n->options.size(), 0);
			for (const auto& s : List(v, "selected")) { int i = s.Int(); if (i >= 0 && i < (int)n->chosen.size()) n->chosen[i] = 1; }
			auto first = std::find(n->chosen.begin(), n->chosen.end(), 1);
			n->selected = first != n->chosen.end() ? (int)(first - n->chosen.begin()) : n->options.empty() ? -1 : 0;
		}
		n->drawItems = n->kind == Kind::List && Flag(v, "draw_items");
		n->rowSize = (int)Num(v, "row_height", 0);
		break;
	default: break;
	}

	std::vector<Value> children = List(v, "children");
	Value child;
	if (Get(v, "child", child)) children.push_back(child);
	for (const auto& c : children) {
		std::unique_ptr<Node> made = Parse(c);
		made->parent = n.get();
		n->children.push_back(std::move(made));
	}
	if ((n->kind == Kind::Margin || n->kind == Kind::Align || n->kind == Kind::HSize || n->kind == Kind::VSize || n->kind == Kind::Group
		|| n->kind == Kind::Scroller) && n->children.size() != 1)
		throw DialogError("PocketDialog: '" + type + "' needs one 'child'");
	return n;
}

void Dialog::Collect(Node& n)
{
	if (n.Focusable()) order_.push_back(&n);
	for (auto& c : n.children) Collect(*c);
}

// 有効・無効が変わったら、焦点を置ける部品を集め直す
void Dialog::Recollect()
{
	Node* f = Focused();
	const int old = focus_;
	order_.clear();
	Collect(*root_);
	auto it = std::find(order_.begin(), order_.end(), f);
	focus_ = it != order_.end() ? (int)(it - order_.begin()) : std::min(std::max(old, 0), (int)order_.size() - 1);
	if (press_ && !press_->enabled) press_ = nullptr;
	if (popup_ && !popup_->enabled) popup_ = nullptr;
}

//---------------------------------------------------------------------------
// 値
//---------------------------------------------------------------------------
std::string Dialog::TextOf(const Node& n) const
{
	if (n.textVar.empty()) return n.text;
	auto it = vars_.find(n.textVar);
	return it == vars_.end() ? n.text : it->second;
}

void Dialog::SetVar(const std::string& name, const std::string& value)
{
	vars_[name] = value;
	bool toggled = false;
	std::function<void(Node&)> apply = [&](Node& n) {
		if (!n.enabledVar.empty() && n.enabledVar == name && n.enabled != Truthy(value)) { n.enabled = !n.enabled; toggled = true; }
		if (n.valueVar == name) {
			if (n.kind == Kind::Check) n.on = Truthy(value);
			else if (n.kind == Kind::Radio) { if (Truthy(value)) TurnOn(n); else n.on = false; }
			else if (n.kind == Kind::Input && n.value != value) { n.value = value; n.caret = n.anchor = value.size(); }
			else if (n.kind == Kind::Slider || n.kind == Kind::Progress) n.pos = std::max(n.min, std::min(n.max, atof(value.c_str())));
			else if (n.kind == Kind::Menu || n.kind == Kind::Cycle || n.kind == Kind::List) {
				n.selected = std::max(n.kind == Kind::List ? -1 : 0, std::min((int)n.options.size() - 1, atoi(value.c_str())));
				n.reveal = n.selected >= 0 ? Node::Center : Node::None;
			}
		}
		for (auto& c : n.children) apply(*c);
	};
	apply(*root_);
	if (toggled) Recollect();
}

std::string Dialog::GetVar(const std::string& name) const
{
	auto it = vars_.find(name);
	return it == vars_.end() ? std::string() : it->second;
}

Dialog::Node* Dialog::Find(const std::string& id) const
{
	std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
		if (n.id == id) return &n;
		for (auto& c : n.children) if (Node* r = find(*c)) return r;
		return nullptr;
	};
	return id.empty() ? nullptr : find(*root_);
}

bool Dialog::SetOptions(const std::string& id, std::vector<std::string> options)
{
	Node* n = Find(id);
	if (!n || (n->kind != Kind::List && n->kind != Kind::Menu && n->kind != Kind::Cycle)) return false;
	if (options.empty() && n->kind != Kind::List) throw DialogError("PocketDialog: setOptions: '" + id + "' needs at least one option");
	n->options = std::move(options);
	n->optionsSerial++;
	n->selected = std::max(n->kind == Kind::List ? -1 : 0, std::min((int)n->options.size() - 1, n->selected));
	if (n->multi) { n->chosen.assign(n->options.size(), 0); n->from = -1; }
	if (!n->valueVar.empty()) vars_[n->valueVar] = std::to_string(n->selected);
	n->masks.clear();
	wanted_.clear();
	if (popup_ == n) popup_ = nullptr;
	if (clicked_ == n) clicked_ = nullptr;
	return true;
}

bool Dialog::SetSelected(const std::string& id, const std::vector<int>& indexes)
{
	Node* n = Find(id);
	if (!n || (n->kind != Kind::List && n->kind != Kind::Menu && n->kind != Kind::Cycle)) return false;
	const int count = (int)n->options.size();
	int to = n->multi ? n->selected : indexes.empty() ? -1 : indexes[0];
	if (n->multi) {
		n->chosen.assign(count, 0);
		int best = INT_MAX;   // 今いる行に近いものへ移る
		for (int i : indexes) if (i >= 0 && i < count) {
			n->chosen[i] = 1;
			if (std::abs(i - n->selected) < best) { best = std::abs(i - n->selected); to = i; }
		}
	}
	n->selected = std::max(n->kind == Kind::List ? -1 : 0, std::min(count - 1, to));
	if (n->selected >= 0) n->reveal = Node::Near;
	if (!n->valueVar.empty()) vars_[n->valueVar] = std::to_string(n->selected);
	return true;
}

Value Dialog::GetSelected(const std::string& id) const
{
	const Node* n = Find(id);
	if (!n || (n->kind != Kind::List && n->kind != Kind::Menu && n->kind != Kind::Cycle)) return Value();
	return n->multi ? ValueOf(*n) : Value((int)n->selected);
}

bool Dialog::SetImage(const std::string& id, int width, int height, std::vector<uint32_t> pixels)
{
	Node* n = Find(id);
	if (!n || n->kind != Kind::Image) return false;
	n->image.w = width; n->image.h = height; n->image.pixels = std::move(pixels);
	n->image.serial = ++maskSerial_;
	return true;
}

bool Dialog::SetFocus(const std::string& id)
{
	for (size_t i = 0; i < order_.size(); i++) if (order_[i]->id == id) {
		popup_ = nullptr;
		showFocus_ = true;
		Focus((int)i, true);
		return true;
	}
	return false;
}

Value Dialog::ValueOf(const Node& n) const
{
	if (n.multi) {
		std::vector<Value> list;
		for (size_t i = 0; i < n.chosen.size(); i++) if (n.chosen[i]) list.push_back((int)i);
		return Value::MakeArray(std::move(list));
	}
	switch (n.kind) {
	case Kind::Check: case Kind::Radio: return Value((int)n.on);
	case Kind::Input: return Value(n.value);
	case Kind::Slider: return Value(n.pos);
	case Kind::Menu: return Value(n.options[n.selected]);   // ElementsDialog と同じく文字
	case Kind::Cycle: case Kind::List: return Value((int)n.selected);
	default: return Value();
	}
}

void Dialog::GetValues(std::map<std::string, Value>& values, std::map<std::string, int>& indexes) const
{
	for (const Node* n : order_) {
		if (n->id.empty() || n->kind == Kind::Button) continue;
		values[n->id] = ValueOf(*n);
		if (!n->options.empty()) indexes[n->id] = n->selected;
	}
}

std::string Dialog::VarText(const Node& n) const
{
	const Value v = !n.options.empty() ? Value(n.selected) : ValueOf(n);
	return host_.realText && v.GetType() == Value::Type::Real ? host_.realText(v.Number()) : v.Text();
}

void Dialog::Notify(Node& n)
{
	if (!n.valueVar.empty()) vars_[n.valueVar] = VarText(n);
	if (!n.id.empty()) pending_.push_back({ n.id, ValueOf(n) });
}

void Dialog::FlushActions()
{
	// 通知の中で画面を操作してもよいように、先に取り出す
	std::vector<std::pair<std::string, Value>> list;
	list.swap(pending_);
	for (const auto& a : list) if (host_.action) host_.action(a.first, a.second);
}

void Dialog::Select(Node& n, int index)
{
	index = std::max(0, std::min((int)n.options.size() - 1, index));
	if (n.multi) {   // 今いる行だけが動く。Shift なら範囲を選ぶ
		if (extend_) Choose(n, index, Pick::Range);
		else if (!n.options.empty()) { MoveRow(n, index); n.from = index; }
		return;
	}
	if (n.options.empty() || index == n.selected) return;
	MoveRow(n, index);
	Notify(n);
}

void Dialog::Choose(Node& n, int index, Pick how)
{
	if (n.options.empty()) return;
	index = std::max(0, std::min((int)n.options.size() - 1, index));
	const std::vector<char> before = n.chosen;
	if (how != Pick::Toggle) std::fill(n.chosen.begin(), n.chosen.end(), 0);
	if (how == Pick::Range) {
		if (n.from < 0 || n.from >= (int)n.options.size()) n.from = std::max(0, n.selected);
		for (int i = std::min(n.from, index); i <= std::max(n.from, index); i++) n.chosen[i] = 1;
	} else {
		n.chosen[index] = how == Pick::Only || !before[index];
		n.from = index;
	}
	MoveRow(n, index);
	if (n.chosen != before) Notify(n);
}

void Dialog::MoveRow(Node& n, int index)
{
	n.selected = index;
	if (n.kind == Kind::List) {
		if (index * n.row < n.scroll.pos) n.scroll.pos = index * n.row;
		else if ((index + 1) * n.row + barGap_ / 3 > n.scroll.pos + n.rect.h) n.scroll.pos = (index + 1) * n.row + barGap_ / 3 - n.rect.h;   // 枠の分も空ける
	}
}

// 同じ親の中で 1 つだけ
void Dialog::TurnOn(Node& n)
{
	if (n.parent) for (auto& c : n.parent->children) if (c->kind == Kind::Radio && c.get() != &n) {
		c->on = false;
		if (!c->valueVar.empty()) vars_[c->valueVar] = "0";
	}
	n.on = true;
}

void Dialog::SetSlider(Node& n, double v)
{
	if (n.step > 0) v = n.min + std::floor((v - n.min) / n.step + 0.5) * n.step;
	v = std::max(n.min, std::min(n.max, v));
	if (v == n.pos) return;
	n.pos = v;
	Notify(n);
}

void Dialog::Step(Node& n, int dir)
{
	if (n.kind == Kind::Slider) SetSlider(n, n.pos + dir * (n.step > 0 ? n.step : (n.max - n.min) / 20));
	else if (n.kind == Kind::Cycle) {
		int count = (int)n.options.size();
		Select(n, (n.selected + dir + count) % count);
	} else Select(n, n.selected + dir);
}

void Dialog::Activate(Node& n)
{
	switch (n.kind) {
	case Kind::Button:
		if (!n.id.empty()) pending_.push_back({ n.id, Value() });
		if (n.close) Close(n.id);
		break;
	case Kind::Check: n.on = !n.on; Notify(n); break;
	case Kind::Radio:
		if (n.on) break;
		TurnOn(n);
		Notify(n);
		break;
	case Kind::Menu:
		popup_ = &n; popupAt_ = n.selected; popupScroll_.pos = INT_MAX / 2;   // 最初の配置で選択中を見せる
		break;
	case Kind::Cycle: Step(n, 1); break;
	default: break;
	}
}

//---------------------------------------------------------------------------
// 配置
//---------------------------------------------------------------------------
static int RowHeight(const Painter& p) { return p.lh + p.S(14); }

const std::vector<std::string>& Dialog::WrappedLines(const Node& n, int width, const Painter& p) const
{
	std::string s = TextOf(n);
	const int lh = p.m.LineHeight(n.textSize);
	if (n.wrap.width != width || n.wrap.lh != lh || n.wrap.text != s) {
		n.wrap.lines = p.m.Wrap(s, n.textSize, n.bold, width);
		n.wrap.width = width; n.wrap.lh = lh; n.wrap.text = std::move(s);
	}
	return n.wrap.lines;
}

int Dialog::NaturalWidth(const Node& n, const Painter& p) const
{
	auto textWidth = [&](const std::string& s, int size, bool bold) {
		int w = 0;
		for (size_t a = 0; a <= s.size();) { size_t b = LineEnd(s, a); w = std::max(w, p.m.Width(s.substr(a, b - a), size, bold)); a = b + 1; }
		return w;
	};
	int w = 0;
	switch (n.kind) {
	case Kind::VTile: for (const auto& c : n.children) w = std::max(w, NaturalWidth(*c, p)); return w;
	case Kind::HTile:
		for (const auto& c : n.children) w += NaturalWidth(*c, p);
		return w + (n.children.empty() ? 0 : ((int)n.children.size() - 1) * p.S(n.gap));
	case Kind::Margin: return NaturalWidth(*n.children[0], p) + p.S(n.size) * 2;
	case Kind::HSize: return p.S(n.size);
	case Kind::Align: case Kind::VSize: return NaturalWidth(*n.children[0], p);
	case Kind::Group: return std::max(NaturalWidth(*n.children[0], p), textWidth(n.text, TextSmall, true)) + p.S(12) * 2;
	case Kind::Scroller: return NaturalWidth(*n.children[0], p) + (n.parent ? p.S(12) : 0);
	case Kind::Space: return p.S(n.size);
	case Kind::Label: return textWidth(TextOf(n), n.textSize, n.bold);
	case Kind::TextBox: {
		std::string s = TextOf(n);
		const int lh = p.m.LineHeight(n.textSize);
		if (n.natural.width < 0 || n.natural.lh != lh || n.natural.text != s) {
			n.natural.width = textWidth(s, n.textSize, n.bold);
			n.natural.lh = lh; n.natural.text = std::move(s);
		}
		return std::min(n.natural.width + p.S(4), p.S(420));
	}
	case Kind::Button: return std::max(p.S(72), p.ButtonWidth(TextOf(n)));
	case Kind::Check: case Kind::Radio: return p.S(26) + textWidth(TextOf(n), TextNormal, false);
	case Kind::Input: return p.S(n.lines > 1 ? 320 : 180);
	case Kind::Slider: case Kind::Progress: return p.S(180);
	case Kind::Image: return p.S(n.size);
	case Kind::Menu: case Kind::Cycle: case Kind::List:
		for (const auto& o : n.options) w = std::max(w, p.m.Width(o, TextNormal, false));
		return std::max(p.S(100), std::min(w + p.S(n.kind == Kind::Cycle ? 72 : 44), p.S(360)));
	}
	return 0;
}

int Dialog::HeightFor(const Node& n, int width, const Painter& p) const
{
	switch (n.kind) {
	case Kind::VTile: {
		int h = n.children.empty() ? 0 : ((int)n.children.size() - 1) * p.S(n.gap);
		for (const auto& c : n.children) h += HeightFor(*c, width, p);
		return h;
	}
	case Kind::HTile: { int h = 0; for (const auto& c : n.children) h = std::max(h, HeightFor(*c, NaturalWidth(*c, p), p)); return h; }
	case Kind::Margin: return HeightFor(*n.children[0], width - p.S(n.size) * 2, p) + p.S(n.size) * 2;
	case Kind::Align: case Kind::HSize: return HeightFor(*n.children[0], width, p);
	case Kind::VSize: return p.S(n.size);
	case Kind::Group: return HeightFor(*n.children[0], width - p.S(12) * 2, p) + p.S(12) * 2 + (n.text.empty() ? 0 : p.lhS);
	case Kind::Scroller: { int h = HeightFor(*n.children[0], width - (n.parent ? p.S(12) : 0), p); return n.size > 0 ? std::min(h, p.S(n.size)) : h; }
	case Kind::Space: return n.parent && n.parent->kind == Kind::VTile ? p.S(n.size) : 0;
	case Kind::Label: { std::string s = TextOf(n); return p.m.LineHeight(n.textSize) * (1 + (int)std::count(s.begin(), s.end(), '\n')); }
	case Kind::TextBox: return p.m.LineHeight(n.textSize) * (int)WrappedLines(n, std::max(1, width), p).size();
	case Kind::Check: case Kind::Radio: return p.lh + p.S(8);
	case Kind::Input: return n.lines > 1 ? p.lh * n.lines + p.S(14) : RowHeight(p);
	case Kind::Progress: return p.S(14);
	case Kind::Image: return p.S(n.tall);
	case Kind::List: return n.size > 0 ? p.S(n.size) : (n.rowSize > 0 ? p.S((float)n.rowSize) : p.lh + p.S(8)) * std::max(3, std::min(8, (int)n.options.size()));
	default: return RowHeight(p);
	}
}

void Dialog::Place(Node& n, int x, int y, int w, int h, const Painter& p)
{
	n.rect = { x, y, std::max(1, w), std::max(1, h) };
	const int gap = p.S(n.gap);
	switch (n.kind) {
	case Kind::VTile: {
		std::vector<int> hs;
		int total = n.children.empty() ? 0 : ((int)n.children.size() - 1) * gap;
		for (const auto& c : n.children) { hs.push_back(HeightFor(*c, w, p)); total += hs.back(); }
		// 入りきらない分は、送れる部品を縮める
		for (size_t i = 0; i < hs.size() && total > h; i++) {
			if (n.children[i]->kind != Kind::Scroller && n.children[i]->kind != Kind::List) continue;
			int cut = std::min(total - h, std::max(0, hs[i] - p.S(80)));
			hs[i] -= cut; total -= cut;
		}
		for (size_t i = 0; i < hs.size(); i++) { Place(*n.children[i], x, y, w, hs[i], p); y += hs[i] + gap; }
		break;
	}
	case Kind::HTile: {
		std::vector<int> ws;
		int total = n.children.empty() ? 0 : ((int)n.children.size() - 1) * gap, flex = 0;
		for (const auto& c : n.children) { ws.push_back(NaturalWidth(*c, p)); total += ws.back(); flex += c->Flexible(); }
		int rest = w - total;
		for (size_t i = 0; i < ws.size() && flex > 0; i++) {
			if (!n.children[i]->Flexible()) continue;
			int add = std::max((n.children[i]->kind == Kind::Space ? 0 : p.S(40)) - ws[i], rest / flex);   // 余白は 0 まで縮める
			ws[i] += add; rest -= add; flex--;
		}
		for (size_t i = 0; i < ws.size(); i++) {
			int ch = std::min(h, HeightFor(*n.children[i], ws[i], p));
			Place(*n.children[i], x, n.alignTop ? y : y + (h - ch) / 2, ws[i], ch, p);
			x += ws[i] + gap;
		}
		break;
	}
	case Kind::Margin: { int d = p.S(n.size); Place(*n.children[0], x + d, y + d, w - d * 2, h - d * 2, p); break; }
	case Kind::Align: { int cw = std::min(w, NaturalWidth(*n.children[0], p)); Place(*n.children[0], x + (w - cw) / 2, y, cw, h, p); break; }
	case Kind::HSize: case Kind::VSize: Place(*n.children[0], x, y, w, h, p); break;
	case Kind::Group: { int d = p.S(12), head = n.text.empty() ? 0 : p.lhS; Place(*n.children[0], x + d, y + d + head, w - d * 2, h - d * 2 - head, p); break; }
	case Kind::Scroller: {
		const Node& c = *n.children[0];
		const int cw = w - (n.parent ? p.S(12) : 0);   // 一番外の枠では、送りの印を余白に置く
		int full = HeightFor(c, cw, p), over = full - h;
		if (c.kind == Kind::VTile)   // 中の一覧を縮めれば済むなら、全体は送らない
			for (const auto& k : c.children)
				if (over > 0 && (k->kind == Kind::Scroller || k->kind == Kind::List)) {
					int cut = std::min(over, std::max(0, HeightFor(*k, cw, p) - p.S(80)));
					over -= cut; full -= cut;
				}
		n.scroll.max = std::max(0, full - h);
		n.scroll.Move(0);
		n.row = p.S(40);
		Place(*n.children[0], x, y - n.scroll.pos, cw, full, p);
		break;
	}
	case Kind::List:
		n.row = n.rowSize > 0 ? std::max(p.lh, p.S((float)n.rowSize)) : p.lh + p.S(8);
		n.scroll.max = std::max(0, (int)n.options.size() * n.row + p.S(4) - h);
		if (n.reveal == Node::Center) n.scroll.pos = n.selected * n.row - (h - n.row) / 2;
		else if (n.reveal == Node::Near) n.scroll.pos = std::min(n.selected * n.row, std::max(n.scroll.pos, (n.selected + 1) * n.row + p.S(4) - h));
		n.reveal = Node::None;
		n.scroll.Move(0);
		break;
	default: break;
	}
}

//---------------------------------------------------------------------------
// 描画
//---------------------------------------------------------------------------
struct Dialog::Draw {
	const Painter& p;
	Frame& out;
	Group g;              // 今の切り取り枠
	Area clip;

	void Begin(const Area& r) { clip = r; g = Group(); g.x = r.x; g.y = r.y; g.w = r.w; g.h = r.h; }
	void End() { if (!g.items.empty()) out.groups.push_back(std::move(g)); g = Group(); }
	void Rect(int x, int y, int w, int h, const char* bg, int r = 0, const char* bc = nullptr, int bw = 0) { p.Rect(g, x - g.x, y - g.y, w, h, bg, r, bc, bw); }
	void Label(int x, int y, int w, const std::string& s, const char* color, int size = TextNormal, bool bold = false) { p.Label(g, x - g.x, y - g.y, w, s, color, size, bold); }
};

static Area Intersect(const Area& a, const Area& b)
{
	int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y), x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
	return { x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0) };
}

void Dialog::Layout(int W, int H, float scale, bool dark, TextMeasure& m, Frame& out)
{
	measure_ = &m;
	float s = scale;
	int w = 0, h = 0, head = 0, pad = 0;
	// 入りきらなければ、送れる部品を縮めた上で全体も少し小さくする (下限 70%)。文字の大きさは変わらないので間隔だけが詰まる
	for (;; s *= 0.9f) {
		const Painter p(m, dark, s);
		pad = p.S(16);
		head = title_.empty() ? 0 : m.LineHeight(TextLarge) + p.S(18);
		w = std::max(NaturalWidth(*root_, p), title_.empty() ? 0 : m.Width(title_, TextLarge, true)) + pad * 2;
		if (width_ > 0) w = std::max(std::min(w, p.S((float)width_)), p.S((float)width_));
		w = std::min(w, W - p.S(16));
		h = std::min(HeightFor(*root_, w - pad * 2, p) + head + pad * 2, height_ > 0 ? p.S((float)height_) : INT_MAX);
		if (h <= H - p.S(16) || s < scale * 0.7f) { h = std::min(h, H - p.S(16)); break; }
	}
	const Painter p(m, dark, s);
	const int edge = std::min(p.S(16), (H - h) / 2), side = std::min(p.S(16), (W - w) / 2);
	surfaceH_ = H;
	panel_ = { halign_ < 0 ? side : halign_ > 0 ? W - w - side : (W - w) / 2, valign_ < 0 ? edge : valign_ > 0 ? H - h - edge : (H - h) / 2, w, h };
	Place(*root_, panel_.x + pad, panel_.y + head + pad, w - pad * 2, h - head - pad * 2, p);

	out.bg = p.p.panel;
	masks_.clear();
	wanted_.clear();
	barWidth_ = p.S(14); barGap_ = p.S(12);
	Draw d{ p, out, {}, {} };
	d.Begin(panel_);
	d.Rect(panel_.x, panel_.y, w, h, p.p.page, 0, p.p.accent, p.hair);
	if (head) {
		d.Rect(panel_.x, panel_.y, w, head, p.p.accent);
		d.Label(panel_.x + pad, panel_.y + p.S(9), w - pad * 2, title_, p.p.onAccent, TextLarge, true);
	}
	Paint(*root_, d);
	d.End();
	opaque_.assign(1, panel_);
	if (popup_) PaintPopup(d);
}

// 絵を、縦横比を保って枠に収まる大きさにして重ねる
void Dialog::PaintImage(Node& n, Draw& d)
{
	const auto& from = n.image;
	if (from.w <= 0 || from.h <= 0 || from.pixels.size() != (size_t)from.w * from.h) return;
	const double k = std::min((double)n.rect.w / from.w, (double)n.rect.h / from.h);
	const int w = std::max(1, (int)(from.w * k + 0.5)), h = std::max(1, (int)(from.h * k + 0.5));
	auto& to = n.fitted;
	if (to.serial != from.serial || to.w != w || to.h != h) {
		to.serial = from.serial; to.w = w; to.h = h;
		to.pixels.assign((size_t)w * h, 0);
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {   // 重なる範囲の平均。透明なところの色は混ぜない
			const int x0 = (int)((long long)x * from.w / w), x1 = std::max(x0 + 1, (int)(((long long)(x + 1) * from.w + w - 1) / w));
			const int y0 = (int)((long long)y * from.h / h), y1 = std::max(y0 + 1, (int)(((long long)(y + 1) * from.h + h - 1) / h));
			unsigned long long a = 0, r = 0, g = 0, b = 0, count = 0;
			for (int sy = y0; sy < std::min(y1, from.h); sy++) for (int sx = x0; sx < std::min(x1, from.w); sx++) {
				const uint32_t c = from.pixels[(size_t)from.w * sy + sx], ca = c >> 24;
				a += ca; r += (c >> 16 & 255) * ca; g += (c >> 8 & 255) * ca; b += (c & 255) * ca; count++;
			}
			if (a) to.pixels[(size_t)w * y + x] = (uint32_t)((a + count / 2) / count) << 24 | (uint32_t)((r + a / 2) / a) << 16 | (uint32_t)((g + a / 2) / a) << 8 | (uint32_t)((b + a / 2) / a);
		}
	}
	Mask m;
	m.clip = d.clip; m.w = w; m.h = h;
	m.x = n.rect.x + (n.rect.w - w) / 2; m.y = n.rect.y + (n.rect.h - h) / 2;
	m.pixels = to.pixels.data(); m.serial = to.serial;
	masks_.push_back(m);
}

void Dialog::Paint(Node& n, Draw& d)
{
	const Painter& p = d.p;
	const Palette& c = p.p;
	const Area& r = n.rect;
	n.clip = Intersect(r, d.clip);
	if (n.kind == Kind::Scroller) {
		Area outer = d.clip;
		d.End();
		d.Begin(n.clip);
		Paint(*n.children[0], d);
		d.End();
		Area bar = r;
		if (!n.parent) bar.w += p.S(12);
		p.ScrollBar(d.out, bar, n.scroll);
		d.Begin(outer);
		return;
	}
	const bool leaf = n.children.empty();
	if (leaf && n.clip.h <= 0) return;
	const bool focus = showFocus_ && !popup_ && Focused() == &n;
	const bool over = n.enabled && !popup_ && !showFocus_ && n.clip.Has(px_, py_);
	const char* fg = !n.enabled ? c.muted : n.color.empty() ? c.fg : n.color.c_str();
	const int mid = r.y + (r.h - p.lh) / 2;
	auto frame = [&](int x, int w) {
		d.Rect(x, r.y, w, r.h, over ? c.hover : c.panel, p.radius, focus ? c.accent : c.line, focus ? p.ring : p.hair);
	};
	switch (n.kind) {
	case Kind::Group:
		d.Rect(r.x, r.y, r.w, r.h, "", p.radius, c.line, p.hair);
		if (!n.text.empty()) d.Label(r.x + p.S(12), r.y + p.S(6), r.w - p.S(24), n.text, c.muted, TextSmall, true);
		break;
	case Kind::Label: {
		std::string s = TextOf(n);
		int y = r.y, lh = p.m.LineHeight(n.textSize);
		for (size_t a = 0; a <= s.size(); y += lh) { size_t b = LineEnd(s, a); d.Label(r.x, y, r.w, s.substr(a, b - a), fg, n.textSize, n.bold); a = b + 1; }
		break;
	}
	case Kind::TextBox: {
		int y = r.y, lh = p.m.LineHeight(n.textSize);
		for (const auto& s : WrappedLines(n, r.w, p)) {
			if (y + lh > d.clip.y && y < d.clip.y + d.clip.h) d.Label(r.x, y, r.w + p.S(4), s, fg, n.textSize, n.bold);
			y += lh;
		}
		break;
	}
	case Kind::Button: {
		bool primary = n.def && n.enabled;
		const char* bg = primary ? c.accent : over ? c.hover : c.panel;
		if (press_ == &n && down_ && n.clip.Has(px_, py_)) bg = primary ? c.fg : c.select;
		d.Rect(r.x, r.y, r.w, r.h, bg, p.radius, focus ? (primary ? c.fg : c.accent) : over || primary ? c.accent : c.line, focus ? p.ring : p.hair);
		std::string s = TextOf(n);
		int tw = p.m.Width(s, TextNormal, false);
		d.Label(r.x + std::max(p.S(6), (r.w - tw) / 2), mid, r.w - p.S(12), s, primary ? c.onAccent : fg);
		break;
	}
	case Kind::Check: case Kind::Radio: {
		int s = p.S(16), y = r.y + (r.h - s) / 2, x = r.x + p.S(3), radius = n.kind == Kind::Radio ? s / 2 : p.S(3);
		if (focus || over) d.Rect(r.x, r.y, r.w, r.h, over ? c.hover : "", p.radius, focus ? c.accent : nullptr, focus ? p.ring : 0);
		d.Rect(x, y, s, s, n.on ? c.accent : c.panel, radius, n.on ? c.accent : c.muted, p.hair);
		if (n.on && n.kind == Kind::Radio) d.Rect(x + (s - p.S(6)) / 2, y + (s - p.S(6)) / 2, p.S(6), p.S(6), c.onAccent, p.S(3));
		else if (n.on) d.Rect(x + p.S(4), y + p.S(4), s - p.S(8), s - p.S(8), c.onAccent, p.S(1));
		d.Label(r.x + p.S(25), mid, r.w - p.S(25), TextOf(n), fg);
		break;
	}
	case Kind::Input: PaintText(n, d, n.showCaret || (!popup_ && Focused() == &n)); break;
	case Kind::Image: PaintImage(n, d); break;
	case Kind::Slider: {
		int k = p.S(16), t = p.S(4), room = std::max(1, r.w - k);
		int at = (int)((n.pos - n.min) / (n.max - n.min) * room + 0.5), y = r.y + r.h / 2;
		d.Rect(r.x + k / 2, y - t / 2, room, t, c.line, t / 2);
		d.Rect(r.x + k / 2, y - t / 2, std::max(1, at), t, c.accent, t / 2);
		d.Rect(r.x + at, y - k / 2, k, k, focus || over ? c.accent : c.panel, k / 2, c.accent, p.ring);
		break;
	}
	case Kind::Progress: {
		int w = (int)((n.pos - n.min) / (n.max - n.min) * r.w + 0.5);
		d.Rect(r.x, r.y, r.w, r.h, c.panel, p.S(4), c.line, p.hair);
		if (w > 0) d.Rect(r.x, r.y, w, r.h, c.accent, p.S(4));
		break;
	}
	case Kind::Menu:
		frame(r.x, r.w);
		d.Label(r.x + p.S(10), mid, r.w - p.S(36), n.options[n.selected], fg);
		d.Label(r.x + r.w - p.S(8) - p.m.Width("▼", TextSmall, false), mid, p.S(40), "▼", c.muted, TextSmall);
		break;
	case Kind::Cycle: {
		frame(r.x, r.w);
		const std::string& s = n.options[n.selected];
		int tw = p.m.Width(s, TextNormal, false);
		d.Label(r.x + p.S(8), mid, p.S(40), "◀", c.muted);
		d.Label(r.x + std::max(p.S(30), (r.w - tw) / 2), mid, r.w - p.S(60), s, fg);
		d.Label(r.x + r.w - p.S(8) - p.m.Width("▶", TextNormal, false), mid, p.S(40), "▶", c.muted);
		break;
	}
	case Kind::List: {
		frame(r.x, r.w);
		Area outer = d.clip;
		d.End();
		d.Begin(Intersect({ r.x + p.ring, r.y + p.ring, r.w - p.ring * 2, r.h - p.ring * 2 }, outer));
		const int maskX = r.x + p.S(6), maskW = std::max(1, r.w - p.S(22));
		if (n.drawItems && (n.maskW != maskW || n.maskH != n.row)) { n.masks.clear(); n.maskW = maskW; n.maskH = n.row; }
		for (int i = std::max(0, n.scroll.pos / n.row); i < (int)n.options.size(); i++) {
			int y = r.y + p.S(2) + i * n.row - n.scroll.pos;
			if (y >= r.y + r.h) break;
			const bool chosen = n.multi ? n.chosen[i] != 0 : i == n.selected;
			if (chosen) d.Rect(r.x, y, r.w, n.row, c.select);
			const char* color = chosen && n.enabled ? c.accent : fg;
			int left = r.x + p.S(10);
			if (n.multi) {   // 選んでいる印と、今いる行の枠
				const int s = p.S(14), by = y + (n.row - s) / 2;
				if (focus && i == n.selected) d.Rect(r.x + p.S(3), y + p.hair, r.w - p.S(18), n.row - p.hair * 2, "", p.S(3), c.accent, p.hair);
				d.Rect(left, by, s, s, chosen && n.enabled ? c.accent : c.panel, p.S(3), chosen && n.enabled ? c.accent : c.muted, p.hair);
				if (chosen) d.Rect(left + p.S(4), by + p.S(4), s - p.S(8), s - p.S(8), n.enabled ? c.onAccent : c.muted, p.S(1));
				left += s + p.S(8);
			}
			if (n.drawItems && host_.drawItem) {
				auto it = n.masks.find(i);
				if (it == n.masks.end()) { wanted_.push_back({ &n, i }); continue; }
				if (!it->second.alpha.empty()) {
					Mask m;
					m.clip = d.clip; m.x = maskX; m.y = y; m.w = maskW; m.h = n.row;
					m.alpha = it->second.alpha.data(); m.serial = it->second.serial;
					m.color = (uint32_t)strtoul(color + 1, nullptr, 16);
					masks_.push_back(m);
					continue;
				}
			}
			d.Label(left, y + (n.row - p.lh) / 2, r.x + r.w - p.S(14) - left, n.options[i], color);
		}
		d.End();
		p.ScrollBar(d.out, r, n.scroll);
		d.Begin(outer);
		break;
	}
	default: break;
	}
	for (auto& child : n.children) Paint(*child, d);
}

void Dialog::PaintText(Node& n, Draw& d, bool focus)
{
	const Painter& p = d.p;
	const Palette& c = p.p;
	const Area r = n.rect;
	d.Rect(r.x, r.y, r.w, r.h, n.readOnly ? c.page : c.panel, p.radius, focus ? c.accent : c.line, focus ? p.ring : p.hair);
	const int inset = p.S(8), room = std::max(1, r.w - inset * 2);
	Area outer = d.clip;
	d.End();
	d.Begin(Intersect({ r.x + inset, r.y + p.ring, room, r.h - p.ring * 2 }, outer));

	auto width = [&](const std::string& s) { return s.empty() ? 0 : p.m.Width(s, TextNormal, false) - 1; };
	size_t start = LineStart(n.value, n.caret);
	int caretX = width(n.value.substr(start, n.caret - start));
	int row = (int)std::count(n.value.begin(), n.value.begin() + start, '\n');
	int rows = 1 + (int)std::count(n.value.begin(), n.value.end(), '\n');
	if (focus) {   // カーソルの見えるところまで送る
		if (caretX < n.firstX) n.firstX = std::max(0, caretX - room / 4);
		else if (caretX > n.firstX + room - p.S(2)) n.firstX = caretX - room + p.S(2);
	} else n.firstX = n.showEnd && n.lines == 1 ? std::max(0, width(n.value) - room + p.S(2)) : 0;
	n.row = p.lh;
	n.scroll.max = std::max(0, rows - n.lines);
	if (focus) {
		if (row < n.scroll.pos) n.scroll.pos = row;
		else if (row >= n.scroll.pos + n.lines) n.scroll.pos = row - n.lines + 1;
	}
	n.scroll.Move(0);
	const int top = r.y + p.S(7);
	if (n.value.empty() && !n.placeholder.empty()) d.Label(r.x + inset, top, room, n.placeholder, c.muted);
	const size_t selA = std::min(n.caret, n.anchor), selB = std::max(n.caret, n.anchor);
	int i = 0;
	for (size_t a = 0; a <= n.value.size(); i++) {
		size_t b = LineEnd(n.value, a);
		if (i >= n.scroll.pos && i < n.scroll.pos + n.lines && b > a) {
			std::string s = n.value.substr(a, b - a);
			if (focus && selA < b && selB > a) {
				int x0 = width(n.value.substr(a, std::max(selA, a) - a)), x1 = width(n.value.substr(a, std::min(selB, b) - a));
				d.Rect(r.x + inset - n.firstX + x0, top + (i - n.scroll.pos) * p.lh, std::max(1, x1 - x0), p.lh, c.select);
			}
			d.Label(r.x + inset - n.firstX, top + (i - n.scroll.pos) * p.lh, width(s) + p.S(8), s, n.enabled ? c.fg : c.muted);
		}
		a = b + 1;
	}
	if (focus) d.Rect(r.x + inset + caretX - n.firstX, top + (row - n.scroll.pos) * p.lh, std::max(1, p.S(1.5f)), p.lh, c.fg);
	d.End();
	if (n.lines > 1 && n.scroll.max) {
		Scroll px;
		px.pos = n.scroll.pos * p.lh; px.max = n.scroll.max * p.lh;
		p.ScrollBar(d.out, r, px);
	}
	d.Begin(outer);
}

void Dialog::PaintPopup(Draw& d)
{
	const Painter& p = d.p;
	Node& n = *popup_;
	const int W = panel_.x * 2 + panel_.w, H = surfaceH_;
	popupRow_ = p.lh + p.S(10);
	int full = popupRow_ * (int)n.options.size() + p.S(8);
	int below = H - (n.rect.y + n.rect.h) - p.S(8), above = n.rect.y - p.S(8);
	bool down = full <= below || below >= above;
	int h = std::min(full, std::max(popupRow_ * 2, down ? below : above));
	popupRect_ = { n.rect.x, down ? n.rect.y + n.rect.h : n.rect.y - h, std::min(n.rect.w, W - n.rect.x), h };
	popupScroll_.max = std::max(0, full - h);
	if (popupScroll_.pos >= INT_MAX / 2) popupScroll_.pos = std::max(0, popupAt_ * popupRow_ - h / 2);
	popupScroll_.Move(0);
	d.Begin(popupRect_);
	d.Rect(popupRect_.x, popupRect_.y, popupRect_.w, h, p.p.panel, 0, p.p.accent, p.hair);
	for (int i = 0; i < (int)n.options.size(); i++) {
		int y = popupRect_.y + p.S(4) + i * popupRow_ - popupScroll_.pos;
		if (y + popupRow_ <= popupRect_.y || y >= popupRect_.y + h) continue;
		if (i == popupAt_) d.Rect(popupRect_.x + p.hair, y, popupRect_.w - p.hair * 2, popupRow_, p.p.select);
		d.Label(popupRect_.x + p.S(10), y + (popupRow_ - p.lh) / 2, popupRect_.w - p.S(24), n.options[i], i == n.selected ? p.p.accent : p.p.fg, TextNormal, i == n.selected);
	}
	d.End();
	p.ScrollBar(d.out, popupRect_, popupScroll_);
	opaque_.push_back(popupRect_);
}

// 見えている行の絵を、スクリプトに少しずつ作らせる (一度に全部作ると、開くのが遅くなる)
void Dialog::Idle()
{
	if (wanted_.empty() || !host_.drawItem || done_) return;
	std::vector<std::pair<Node*, int>> list;
	list.swap(wanted_);   // 残りは次の Layout がまた挙げる
	const uint32_t start = Now();
	for (const auto& w : list) {
		Node& n = *w.first;
		const int width = n.maskW, height = n.maskH, options = n.optionsSerial;
		std::vector<uint8_t> alpha;
		bool drawn = host_.drawItem(n.id, w.second, width, height, alpha) && alpha.size() == (size_t)width * height;
		if (done_) return;
		if (n.maskW != width || n.maskH != height || n.optionsSerial != options) return;   // 描いている間に、大きさか選択肢が変わった
		if (!drawn) alpha.clear();
		Node::Mask& m = n.masks[w.second];
		m.alpha = std::move(alpha);
		m.serial = ++maskSerial_;
		if (Now() - start > 12) return;
	}
}

//---------------------------------------------------------------------------
// 操作
//---------------------------------------------------------------------------
// 既定のボタンを押したことにする
bool Dialog::PressPrimary()
{
	for (Node* b : order_) if (b->kind == Kind::Button && b->def) { Activate(*b); return true; }
	return false;
}

// 焦点を置けない長い文を、キーで送る
void Dialog::ScrollText(int pages, int rows)
{
	std::function<Node*(Node&)> find = [&](Node& n) -> Node* {
		for (auto& c : n.children) if (Node* r = find(*c)) return r;
		return n.kind == Kind::Scroller && n.scroll.max > 0 ? &n : nullptr;
	};
	if (Node* s = find(*root_)) s->scroll.Move(pages * std::max(1, s->rect.h - s->row) + rows * s->row);
}

Dialog::Node* Dialog::BarAt(Node& n, int x, int y) const
{
	for (auto& c : n.children) if (Node* r = BarAt(*c, x, y)) return r;
	if ((n.kind != Kind::Scroller && n.kind != Kind::List) || n.scroll.max <= 0) return nullptr;
	const int right = n.rect.x + n.rect.w + (&n == root_.get() ? barGap_ : 0);
	return x >= right - barWidth_ && x < right && y >= n.clip.y && y < n.clip.y + n.clip.h ? &n : nullptr;
}

void Dialog::DragBar(int y)
{
	Node& n = *bar_;
	const int len = std::max(barWidth_ * 2, (int)((long long)n.rect.h * n.rect.h / (n.rect.h + n.scroll.max)));
	const int room = std::max(1, n.rect.h - len);
	n.scroll.pos = (int)((long long)n.scroll.max * std::max(0, std::min(room, y - n.rect.y - len / 2)) / room);
}

Dialog::Node* Dialog::Focused() const { return focus_ >= 0 && focus_ < (int)order_.size() ? order_[focus_] : nullptr; }

bool Dialog::WantsText() const
{
	const Node* n = Focused();
	return n && !popup_ && n->kind == Kind::Input;
}

bool Dialog::Caret(Area& area, int& cursor) const
{
	const Node* n = Focused();
	if (!WantsText() || n->readOnly || !measure_ || n->rect.w <= 1) return false;   // 変えられない欄では IME も画面キーボードも出さない
	size_t start = LineStart(n->value, n->caret);
	int row = (int)std::count(n->value.begin(), n->value.begin() + start, '\n') - n->scroll.pos;
	std::string s = n->value.substr(start, n->caret - start);
	int inset = std::max(4, (n->rect.h - n->row * n->lines) / 2);
	area = { n->rect.x + inset, n->rect.y + inset + row * n->row, std::max(1, n->rect.w - inset * 2), n->row };
	cursor = std::max(0, std::min(area.w, (s.empty() ? 0 : measure_->Width(s, TextNormal, false)) - n->firstX));
	return true;
}

void Dialog::ScrollInto(Node& n)
{
	for (Node* s = n.parent; s; s = s->parent) {
		if (s->kind != Kind::Scroller) continue;
		int top = n.rect.y - s->rect.y, bottom = top + n.rect.h;
		if (top < 0) s->scroll.Move(top - s->row / 4);
		else if (bottom > s->rect.h) s->scroll.Move(bottom - s->rect.h + s->row / 4);
	}
}

void Dialog::Focus(int index, bool reveal)
{
	if (index < 0 || index >= (int)order_.size()) return;
	focus_ = index;
	if (reveal) ScrollInto(*order_[index]);
}

bool Dialog::MoveFocus(int dx, int dy)
{
	Node* from = Focused();
	if (!from) return false;
	const int cx = from->rect.x + from->rect.w / 2, cy = from->rect.y + from->rect.h / 2;
	long long best = LLONG_MAX;
	int found = -1;
	for (int i = 0; i < (int)order_.size(); i++) {
		const Area& r = order_[i]->rect;
		if (i == focus_) continue;
		// 進む向きに重ならず並んでいるものだけ。横にずれた量は重く見る
		long long ahead = dy > 0 ? r.y - cy : dy < 0 ? cy - (r.y + r.h) : dx > 0 ? r.x - cx : cx - (r.x + r.w);
		if (ahead < 0) continue;
		long long side = dy ? std::max(0, std::max(r.x - (from->rect.x + from->rect.w), from->rect.x - (r.x + r.w)))
			: std::max(0, std::max(r.y - (from->rect.y + from->rect.h), from->rect.y - (r.y + r.h)));
		if (dx && side > 0) continue;
		long long off = dy ? std::abs(r.x - from->rect.x) : std::abs(r.y + r.h / 2 - cy);
		long long score = ahead * 1000 + side * 3000 + off;
		if (score < best) { best = score; found = i; }
	}
	if (found >= 0) Focus(found, true);
	return found >= 0;
}

void Dialog::OnKey(Key key)
{
	showFocus_ = true;
	if (popup_) {
		auto move = [&](int d) {
			popupAt_ = std::max(0, std::min((int)popup_->options.size() - 1, popupAt_ + d));
			if (popupAt_ * popupRow_ < popupScroll_.pos) popupScroll_.pos = popupAt_ * popupRow_;
			else if ((popupAt_ + 1) * popupRow_ + popupRow_ / 2 > popupScroll_.pos + popupRect_.h) popupScroll_.pos = (popupAt_ + 1) * popupRow_ + popupRow_ / 2 - popupRect_.h;
		};
		const int page = std::max(1, popupRect_.h / popupRow_ - 1);
		switch (key) {
		case Key::Up: move(-1); break;
		case Key::Down: move(1); break;
		case Key::PageUp: move(-page); break;
		case Key::PageDown: move(page); break;
		case Key::Home: move(-(int)popup_->options.size()); break;
		case Key::End: move((int)popup_->options.size()); break;
		case Key::Ok: { Node* n = popup_; popup_ = nullptr; Select(*n, popupAt_); break; }
		case Key::Back: popup_ = nullptr; break;
		default: break;
		}
		return;
	}
	Node* n = Focused();
	if (key == Key::Back) { Close(std::string()); return; }
	if (!n) return;
	if (key == Key::Next || key == Key::Prev) {
		int count = (int)order_.size();
		Focus((focus_ + (key == Key::Next ? 1 : count - 1)) % count, true);
		return;
	}
	if (n->kind == Kind::Input) {
		std::string& v = n->value;
		size_t start = LineStart(v, n->caret);
		switch (key) {
		case Key::Left: case Key::Right: {
			const bool left = key == Key::Left;
			// 選んでいるときは、その端へ
			if (n->Selecting() && !extend_) n->MoveTo(left ? std::min(n->caret, n->anchor) : std::max(n->caret, n->anchor), false);
			else n->MoveTo(left ? PrevChar(v, n->caret) : NextChar(v, n->caret), extend_);
			return;
		}
		case Key::Home: n->MoveTo(start, extend_); return;
		case Key::End: n->MoveTo(LineEnd(v, n->caret), extend_); return;
		case Key::Erase:
			EraseBefore(*n);
			return;
		case Key::Up: case Key::Down:
			if (n->lines > 1) {
				bool up = key == Key::Up;
				size_t end = LineEnd(v, n->caret);
				if (up ? start > 0 : end < v.size()) {
					size_t column = n->caret - start, to = up ? LineStart(v, start - 1) : end + 1;
					n->caret = std::min(to + column, LineEnd(v, to));
					while (n->caret > to && ((unsigned char)v[n->caret < v.size() ? n->caret : v.size() - 1] & 0xc0) == 0x80 && n->caret < v.size()) n->caret--;
					n->MoveTo(n->caret, extend_);
					return;
				}
			}
			break;   // 端まで来たら次の部品へ
		case Key::Ok:
			if (n->lines > 1) { OnText("\n"); return; }
			// 1 行の欄の Enter は、既定のボタンを押したことにする
			PressPrimary();
			return;
		default: return;
		}
	}
	switch (key) {
	case Key::Up: case Key::Down: {
		int d = key == Key::Down ? 1 : -1;
		if (n->kind == Kind::List && n->selected + d >= 0 && n->selected + d < (int)n->options.size()) Select(*n, n->selected + d);
		else if (!MoveFocus(0, d)) ScrollText(0, d);
		break;
	}
	case Key::Left: case Key::Right: {
		int d = key == Key::Right ? 1 : -1;
		if (n->kind == Kind::Slider || n->kind == Kind::Cycle) Step(*n, d);
		else MoveFocus(d, 0);
		break;
	}
	case Key::PageUp: case Key::PageDown:
		if (n->kind == Kind::List) Select(*n, n->selected + (key == Key::PageDown ? 1 : -1) * std::max(1, n->rect.h / n->row - 1));
		else if (n->kind == Kind::Slider) SetSlider(*n, n->pos + (key == Key::PageDown ? 1 : -1) * std::max(n->step, (n->max - n->min) / 5));
		else ScrollText(key == Key::PageDown ? 1 : -1, 0);
		break;
	case Key::Home: if (n->kind == Kind::List) Select(*n, 0); break;
	case Key::End: if (n->kind == Kind::List) Select(*n, (int)n->options.size() - 1); break;
	case Key::Ok:
		if (n->multi) { if (n->selected >= 0) Choose(*n, n->selected, Pick::Toggle); }
		else if (n->kind == Kind::List) PressPrimary();   // 一覧の Enter は、既定のボタンを押したことにする
		else Activate(*n);
		break;
	default: break;
	}
}

void Dialog::OnDelete()
{
	Node* n = Focused();
	if (!WantsText() || n->readOnly) return;
	if (n->EraseSelection()) { Notify(*n); return; }
	if (n->caret >= n->value.size()) return;
	n->value.erase(n->caret, NextChar(n->value, n->caret) - n->caret);
	Notify(*n);
}

void Dialog::OnText(const std::string& utf8)
{
	if (WantsText()) Insert(*Focused(), utf8);
}

void Dialog::SelectAll()
{
	Node* n = Focused();
	if (n && n->multi && !popup_) {
		const bool all = std::find(n->chosen.begin(), n->chosen.end(), 0) == n->chosen.end();
		std::fill(n->chosen.begin(), n->chosen.end(), 1);
		if (!all) Notify(*n);
		return;
	}
	if (!WantsText()) return;
	n->anchor = 0;
	n->caret = n->value.size();
}

std::string Dialog::TakeSelection(bool cut)
{
	if (!WantsText()) return std::string();
	Node* n = Focused();
	size_t a = std::min(n->caret, n->anchor), b = std::max(n->caret, n->anchor);
	std::string s = n->value.substr(a, b - a);
	if (cut && !n->readOnly && n->EraseSelection()) Notify(*n);
	return s;
}

void Dialog::EraseBefore(Node& n)
{
	if (n.readOnly) return;
	if (n.EraseSelection()) { Notify(n); return; }
	if (n.caret == 0) return;
	size_t p = PrevChar(n.value, n.caret);
	n.value.erase(p, n.caret - p);
	n.caret = n.anchor = p;
	Notify(n);
}

void Dialog::Insert(Node& node, const std::string& utf8)
{
	Node* n = &node;
	if (n->readOnly) return;
	std::string add;
	for (char c : utf8) {
		if (c == '\r') continue;
		if (c == '\n' && n->lines == 1) { add += ' '; continue; }
		if ((unsigned char)c < 0x20 && c != '\n') continue;
		add += c;
	}
	if (add.empty()) return;
	const bool erased = n->EraseSelection();
	if (n->maxChars > 0) {
		auto length = [](const std::string& s) { int k = 0; for (unsigned char c : s) k += (c & 0xc0) != 0x80; return k; };
		int room = n->maxChars - length(n->value);
		while (!add.empty() && length(add) > room) add.erase(LastCharStart(add));
	}
	if (add.empty()) { if (erased) Notify(*n); return; }
	n->value.insert(n->caret, add);
	n->MoveTo(n->caret + add.size(), false);
	Notify(*n);
}

Dialog::Node* Dialog::At(int x, int y) const
{
	for (Node* n : order_) if (n->clip.Has(x, y)) return n;
	return nullptr;
}

void Dialog::CaretAt(Node& n, int x, int y, bool extend)
{
	if (!measure_) return;
	int inset = std::max(4, (n.rect.h - n.row * n.lines) / 2);
	int row = std::max(0, (y - n.rect.y - inset) / std::max(1, n.row)) + n.scroll.pos;
	size_t start = 0;
	while (row-- > 0) { size_t e = LineEnd(n.value, start); if (e >= n.value.size()) break; start = e + 1; }
	size_t end = LineEnd(n.value, start), at = start;
	int want = x - n.rect.x - inset + n.firstX, last = 0;
	while (at < end) {
		size_t next = NextChar(n.value, at);
		int w = measure_->Width(n.value.substr(start, next - start), TextNormal, false);
		if ((last + w) / 2 > want) break;
		last = w; at = next;
	}
	n.MoveTo(at, extend);
}

void Dialog::OnPointer(int x, int y, bool down)
{
	if (x != px_ || y != py_ || down != down_) showFocus_ = false;
	px_ = x; py_ = y;
	const bool pressed = down && !down_, released = !down && down_;
	down_ = down;
	if (popup_) {
		bool in = popupRect_.Has(x, y);
		int index = in ? (y - popupRect_.y + popupScroll_.pos) / popupRow_ : -1;
		if (in) popupAt_ = std::max(0, std::min((int)popup_->options.size() - 1, index));
		if (pressed) { pressPopup_ = in; if (!in) popup_ = nullptr; }
		else if (released && pressPopup_) { pressPopup_ = false; if (in) { Node* n = popup_; popup_ = nullptr; Select(*n, popupAt_); } }
		return;
	}
	if (bar_) {
		if (down) DragBar(y);
		else bar_ = nullptr;
		return;
	}
	if (pressed && (bar_ = BarAt(*root_, x, y))) { press_ = nullptr; DragBar(y); return; }
	if (pressed) {
		press_ = At(x, y);
		if (press_) for (size_t i = 0; i < order_.size(); i++) if (order_[i] == press_) Focus((int)i, false);
		if (press_ && press_->kind == Kind::Input) CaretAt(*press_, x, y, false);
		if (press_ && press_->kind == Kind::List) {
			int index = (y - press_->rect.y + press_->scroll.pos) / press_->row;
			if (index >= 0 && index < (int)press_->options.size()) {
				if (!press_->multi) Select(*press_, index);
				else Choose(*press_, index, extend_ ? Pick::Range : toggle_ || x < press_->rect.x + press_->row ? Pick::Toggle : Pick::Only);   // 印のところなら足し引き
			}
		}
	}
	else if (press_ && down && press_->kind == Kind::Input) CaretAt(*press_, x, y, true);   // なぞって選ぶ
	if (press_ && down && press_->kind == Kind::Slider) {
		const Area& r = press_->rect;
		int k = std::min(r.h, r.w) / 2;
		SetSlider(*press_, press_->min + (press_->max - press_->min) * (x - r.x - k / 2.0) / std::max(1, r.w - k));
	}
	if (released) {
		Node* n = press_;
		press_ = nullptr;
		if (n && n == At(x, y)) {
			if (n->kind == Kind::Cycle) Step(*n, x < n->rect.x + n->rect.w / 2 ? -1 : 1);
			else if (n->kind == Kind::List) {
				const int index = (y - n->rect.y + n->scroll.pos) / n->row;
				const uint32_t now = Now();
				if (n->multi && (extend_ || toggle_ || x < n->rect.x + n->row)) clicked_ = nullptr;
				else if (n->doubleClick && clicked_ == n && clickedAt_ == index && index < (int)n->options.size() && now - clickedTick_ < 500) {
					clicked_ = nullptr;
					if (n->doubleId.empty()) PressPrimary();
					else pending_.push_back({ n->doubleId, Value((int)index) });
				} else { clicked_ = n; clickedAt_ = index; clickedTick_ = now; }
			}
			else Activate(*n);
		}
	}
}

void Dialog::OnScroll(int x, int y, int dy)
{
	if (popup_) { popupScroll_.Move(dy); return; }
	std::function<bool(Node&)> send = [&](Node& n) {
		for (auto& c : n.children) if (send(*c)) return true;
		if (!n.clip.Has(x, y)) return false;
		if (n.kind == Kind::Input && n.lines > 1) return n.scroll.Move(dy > 0 ? 1 : -1);
		return (n.kind == Kind::Scroller || n.kind == Kind::List) && n.scroll.Move(dy);
	};
	press_ = nullptr;
	send(*root_);
}

//---------------------------------------------------------------------------
// 読み上げ。部品の名前・種類・値・焦点を一覧にする
//---------------------------------------------------------------------------
namespace {
using a11y::node_id;
using a11y::rect;

// 画面 | 部品 | 選択肢 (1 から。0 は部品そのもの)。OS へ出す側が使うのは下の 56 bit
node_id SpeechId(int dialog, int node, int option = 0) { return (node_id)(dialog & 0xff) << 48 | (node_id)node << 24 | (node_id)option; }

rect SpeechRect(const Area& r) { return rect{ (float)r.x, (float)r.y, (float)(r.x + r.w), (float)(r.y + r.h) }; }
std::string SpeechNumber(double v) { char tmp[32]; snprintf(tmp, sizeof(tmp), "%.10g", v); return tmp; }
} // anonymous

struct Dialog::Speech {
	a11y::snapshot& out;
	node_id Add(a11y::node&& n) { out.nodes.push_back(std::move(n)); return out.nodes.back().id; }
};

// 名前。文字を持たない部品は、すぐ前に並んでいる見出しを名前にする
std::string Dialog::SpokenName(const Node& n) const
{
	if (!n.a11y.name.empty()) return n.a11y.name;
	const bool own = n.kind == Kind::Button || n.kind == Kind::Check || n.kind == Kind::Radio || n.kind == Kind::Label || n.kind == Kind::TextBox;
	if (own || n.kind == Kind::Group) {
		std::string s = TextOf(n);
		if (!s.empty() || !own || n.kind == Kind::Label || n.kind == Kind::TextBox) return s;
	}
	for (const Node* p = &n; p->parent; p = p->parent) {
		const auto& in = p->parent->children;
		size_t i = 0;
		while (in[i].get() != p) i++;
		std::string name;
		bool blocked = false;
		while (i-- > 0) {
			const Node* s = in[i].get();
			while (s->children.size() == 1 && s->kind != Kind::Group && s->kind != Kind::Scroller) s = s->children[0].get();
			if (s->kind == Kind::Space) continue;
			if (s->kind != Kind::Label && s->kind != Kind::TextBox) { blocked = true; break; }
			std::string text = TextOf(*s);
			if (s->a11y.hidden || text.empty() || text.size() > 400) continue;
			name = name.empty() ? text : text + " " + name;
		}
		if (!name.empty()) return name;
		if (blocked) break;
		if (p->parent->kind == Kind::Group && !p->parent->text.empty()) return p->parent->text;
	}
	return n.placeholder;
}

// 入力欄の文字を、1 文字ずつ読めるように渡す
void Dialog::SpeakText(Node& n, a11y::node& out)
{
	if (!measure_) return;
	std::map<std::string, float> widths;   // 同じ字は 1 回だけ測る
	auto width = [&](const std::string& s) {
		auto it = widths.find(s);
		return it != widths.end() ? it->second : widths[s] = (float)std::max(0, measure_->Width(s, TextNormal, false) - 1);
	};
	const std::string& v = n.value;
	const int inset = std::max(4, (n.rect.h - n.row * n.lines) / 2);
	a11y::text_selection sel;
	int line = 0;
	float x = 0;
	auto begin = [&] {
		a11y::text_run r;
		const float left = (float)(n.rect.x + inset - n.firstX) + x, top = (float)(n.rect.y + inset + (line - n.scroll.pos) * n.row);
		r.bounds = rect{ left, top, left, top + n.row };
		out.text_runs.push_back(std::move(r));
	};
	begin();
	bool space = true;
	for (size_t p = 0;;) {
		a11y::text_run* r = &out.text_runs.back();
		if (r->char_lengths.size() >= 255) { begin(); r = &out.text_runs.back(); }   // 1 つに 255 字まで
		const a11y::text_position here{ (uint32_t)out.text_runs.size() - 1, (uint32_t)r->char_lengths.size() };
		if (p == n.anchor) sel.anchor = here;
		if (p == n.caret) sel.focus = here;
		if (p >= v.size()) break;
		const size_t next = NextChar(v, p);
		const std::string c = v.substr(p, next - p);
		const bool blank = c == " " || c == "\n" || c == "　";
		if (space && !blank) r->word_starts.push_back((uint8_t)r->char_lengths.size());
		space = blank;
		const float w = c == "\n" ? 0 : width(c);
		r->text += c;
		r->char_lengths.push_back((uint8_t)(next - p));
		r->char_positions.push_back(r->bounds.right - r->bounds.left);
		r->char_widths.push_back(w);
		r->bounds.right += w;
		x += w;
		p = next;
		if (c == "\n") { line++; x = 0; begin(); }
	}
	out.selection = sel;
}

void Dialog::Speak(Node& n, Speech& s, std::vector<node_id>& siblings)
{
	using namespace a11y;
	if (n.a11y.hidden) return;
	node o;
	o.id = SpeechId(serial_, n.serial);
	o.debug_id = n.id;
	o.bounds = SpeechRect(n.kind == Kind::Label || n.kind == Kind::TextBox ? n.rect : n.clip);
	const uint32_t press = bit(action::click) | bit(action::focus), step = bit(action::increment) | bit(action::decrement) | bit(action::set_value) | bit(action::focus);
	switch (n.kind) {
	case Kind::Group: if (!n.text.empty() || !n.a11y.name.empty()) o.role = role::generic; break;
	case Kind::Label: case Kind::TextBox: o.role = role::label; break;
	case Kind::Button: o.role = role::button; o.actions = press; break;
	case Kind::Check: o.role = role::check_box; o.actions = press; break;
	case Kind::Radio: o.role = role::radio_button; o.actions = press; break;
	case Kind::Input:
		o.role = n.lines > 1 ? role::multiline_text_input : role::text_input;
		o.actions = bit(action::focus) | bit(action::set_text_selection);
		if (n.readOnly) o.states |= state::read_only;
		else o.actions |= bit(action::set_value);
		o.value = n.value;
		SpeakText(n, o);
		break;
	case Kind::Slider: case Kind::Progress:
		o.role = n.kind == Kind::Slider ? role::slider : role::progress_indicator;
		if (n.kind == Kind::Slider) o.actions = step;
		o.num_value = n.pos; o.num_min = n.min; o.num_max = n.max;
		if (n.step > 0) o.num_step = n.step;
		o.value = SpeechNumber(n.pos);
		break;
	case Kind::Menu: o.role = role::combo_box; o.actions = press | bit(action::set_value); o.value = n.options[n.selected]; break;
	case Kind::Cycle: o.role = role::spin_button; o.actions = step; o.value = n.options[n.selected]; break;
	case Kind::List: o.role = role::list; o.actions = bit(action::focus); break;
	case Kind::Image: if (!n.a11y.name.empty()) o.role = role::image; break;   // 名前の無い絵は飾り
	default: break;
	}
	if (!n.a11y.role.empty()) if (auto r = role_from_name(n.a11y.role)) o.role = *r;
	const bool live = !n.a11y.live.empty();
	if (live) { o.live = n.a11y.live == "assertive" ? a11y::live::assertive : a11y::live::polite; if (o.role == role::label) o.role = role::status; }
	if (o.role == role::none) {   // 並べるだけの部品
		for (auto& c : n.children) Speak(*c, s, siblings);
		return;
	}
	o.name = SpokenName(n);
	if (o.role == role::label && o.name.empty()) return;
	o.description = n.a11y.description;
	if (!n.a11y.valueVar.empty()) o.value = GetVar(n.a11y.valueVar);
	const bool focused = Focused() == &n;
	if (n.Focusable()) o.states |= state::focusable;
	else if (o.actions) { o.states |= state::disabled; o.actions = 0; }
	if (n.on) o.states |= state::checked;
	if (focused) s.out.focus = o.id;

	const size_t at = s.out.nodes.size();
	siblings.push_back(o.id);
	s.out.nodes.push_back(std::move(o));
	std::vector<node_id> children;
	for (auto& c : n.children) Speak(*c, s, children);
	const bool open = popup_ == &n;
	if (n.kind == Kind::List || open) {
		if (open) s.out.nodes[at].states |= state::expanded;
		const int current = open ? popupAt_ : n.selected;
		for (int i = 0; i < (int)n.options.size(); i++) {
			node c;
			c.id = SpeechId(serial_, n.serial, i + 1);
			if (!n.id.empty()) c.debug_id = n.id + "#" + std::to_string(i);
			c.role = role::list_item;
			c.name = n.options[i];
			if (n.enabled) { c.actions = press; c.states = state::focusable; }
			if (n.multi ? n.chosen[i] != 0 : i == n.selected) c.states |= state::selected;
			const Area& box = open ? popupRect_ : n.rect;
			const int row = open ? popupRow_ : n.row;
			Area r{ box.x, box.y + i * row - (open ? popupScroll_.pos : n.scroll.pos), box.w, row };
			r = Intersect(r, open ? popupRect_ : n.clip);
			if (r.w > 0 && r.h > 0) c.bounds = SpeechRect(r);
			if (focused && i == current) s.out.focus = c.id;
			children.push_back(c.id);
			s.out.nodes.push_back(std::move(c));
		}
	}
	s.out.nodes[at].children = std::move(children);
}

bool Dialog::A11yTree(a11y::snapshot& out)
{
	using namespace a11y;
	node top, box;   // いちばん上は窓の代わり。名前を付けると、読み上げソフトから見た窓の題名が置き換わるので空のまま
	top.id = out.root = SpeechId(serial_, 0, 1);
	top.role = role::window;
	box.id = SpeechId(serial_, 0, 2);
	box.role = role::dialog;
	box.name = title_;
	box.states = state::modal;
	top.bounds = box.bounds = SpeechRect(panel_);
	top.children.push_back(box.id);
	out.nodes.push_back(std::move(top));
	out.nodes.push_back(std::move(box));
	out.focus = out.nodes[1].id;
	Speech s{ out };
	std::vector<node_id> children;
	Speak(*root_, s, children);
	out.nodes[1].children = std::move(children);
	for (node& f : out.nodes) if (f.id == out.focus) { f.states |= state::focused; break; }
	return true;
}

void Dialog::A11yPerform(node_id id, a11y::action act, const a11y::action_arg& arg)
{
	using a11y::action;
	if ((int)(id >> 48 & 0xff) != (serial_ & 0xff)) return;   // 閉じた画面あての操作
	const int serial = (int)(id >> 24 & 0xffffff), option = (int)(id & 0xffffff) - 1;
	int at = 0;
	while (at < (int)order_.size() && order_[at]->serial != serial) at++;
	if (at == (int)order_.size()) return;
	Node& n = *order_[at];
	showFocus_ = true;
	if (option >= 0) {
		if (option >= (int)n.options.size()) return;
		if (popup_ == &n && act == action::focus) { popupAt_ = option; popupScroll_.pos = INT_MAX / 2; return; }
		popup_ = nullptr;
		Focus(at, true);
		extend_ = false;
		if (n.multi && act == action::click) Choose(n, option, Pick::Toggle);
		else Select(n, option);
		return;
	}
	const bool opened = popup_ == &n;
	popup_ = nullptr;
	Focus(at, true);
	switch (act) {
	case action::click: if (!opened) Activate(n); break;
	case action::increment: case action::decrement: Step(n, act == action::increment ? 1 : -1); break;
	case action::set_value:
		if (n.kind == Kind::Slider) {
			if (arg.number) SetSlider(n, *arg.number);
			else if (arg.text && !arg.text->empty()) SetSlider(n, atof(arg.text->c_str()));
		} else if (n.kind == Kind::Input && arg.text) {
			if (n.readOnly) break;
			n.anchor = 0;
			n.caret = n.value.size();
			if (!arg.text->empty()) Insert(n, *arg.text);
			else if (n.EraseSelection()) Notify(n);
		} else if (arg.text) {
			auto it = std::find(n.options.begin(), n.options.end(), *arg.text);
			if (it != n.options.end()) Select(n, (int)(it - n.options.begin()));
		}
		break;
	case action::set_text_selection:
		if (n.kind == Kind::Input && arg.selection) {
			a11y::node now;
			SpeakText(n, now);
			auto offset = [&](const a11y::text_position& p) {
				size_t to = 0;
				for (size_t i = 0; i < now.text_runs.size() && i <= p.run; i++)
					for (size_t k = 0; k < now.text_runs[i].char_lengths.size() && (i < p.run || k < p.index); k++) to += now.text_runs[i].char_lengths[k];
				return to;
			};
			n.anchor = offset(arg.selection->anchor);
			n.caret = offset(arg.selection->focus);
		}
		break;
	default: break;
	}
}

//---------------------------------------------------------------------------
// 画面のキーボード。パッドや画面だけの機種で文字を打つ (漢字への変換は無い)
//---------------------------------------------------------------------------
namespace {

const char* const KeyPages[][5] = {
	{ "あいうえおかきくけこ", "さしすせそたちつてと", "なにぬねのはひふへほ", "まみむめもやゆよらり", "るれろわをんー、。・" },
	{ "アイウエオカキクケコ", "サシスセソタチツテト", "ナニヌネノハヒフヘホ", "マミムメモヤユヨラリ", "ルレロワヲンー、。・" },
	{ "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm,.?", "@_/:;!'\"()" },
	{ "1234567890", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM,.?", "@_/:;!'\"()" },
	{ "！？「」『』（）【】", "…―～☆★♪○●◎※", "０１２３４５６７８９", "＋－×÷＝％＆＃＊＠", "→←↑↓々〇／：；￥" },
};
enum { PageHira, PageKata, PageLower, PageUpper, PageSign };

std::vector<std::string> Chars(const std::string& s)
{
	std::vector<std::string> out;
	for (size_t a = 0; a < s.size();) { size_t b = NextChar(s, a); out.push_back(s.substr(a, b - a)); a = b; }
	return out;
}

// 濁点・半濁点・小さい字を順に替える (か → が → か、は → ば → ぱ → は、つ → っ → づ → つ)
std::string NextVariant(const std::string& c)
{
	static const char* const rings[] = {
		"かが", "きぎ", "くぐ", "けげ", "こご", "さざ", "しじ", "すず", "せぜ", "そぞ", "ただ", "ちぢ", "つっづ", "てで", "とど",
		"はばぱ", "ひびぴ", "ふぶぷ", "へべぺ", "ほぼぽ", "あぁ", "いぃ", "うぅゔ", "えぇ", "おぉ", "やゃ", "ゆゅ", "よょ", "わゎ",
		"カガヵ", "キギ", "クグ", "ケゲヶ", "コゴ", "サザ", "シジ", "スズ", "セゼ", "ソゾ", "タダ", "チヂ", "ツッヅ", "テデ", "トド",
		"ハバパ", "ヒビピ", "フブプ", "ヘベペ", "ホボポ", "アァ", "イィ", "ウゥヴ", "エェ", "オォ", "ヤャ", "ユュ", "ヨョ", "ワヮ",
	};
	for (const char* r : rings) {
		std::vector<std::string> v = Chars(r);
		for (size_t i = 0; i < v.size(); i++) if (v[i] == c) return v[(i + 1) % v.size()];
	}
	return std::string();
}

} // anonymous

bool Dialog::OnPad(PadButton button)
{
	if (!keyboard_) return false;
	switch (button) {
	case PadButton::West: keyboard_("bs"); break;
	case PadButton::North: keyboard_("space"); break;
	case PadButton::LeftShoulder: keyboard_("left"); break;
	case PadButton::RightShoulder: keyboard_("right"); break;
	case PadButton::Start: Close("done"); break;
	}
	return true;
}

// 出したら待たずに戻る。閉じたら続き (最後の関数) が動く
void Dialog::OpenKeyboard()
{
	Node* target = Focused();
	if (!host_.open || !WantsText() || target->readOnly) return;
	auto item = [](const char* type) { return Value::MakeDict().Set("type", type); };
	auto line = [&](std::vector<Value> children, int gap) { return item("htile").Set("gap", gap).Set("children", Value::MakeArray(std::move(children))); };
	auto button = [&](const std::string& id, const char* text, int width, const char* textVar = nullptr, const char* flag = nullptr, const char* flag2 = nullptr) {
		Value b = item("button");
		b.Set("id", id).Set("text", text);
		if (textVar) b.Set("text_var", textVar);
		if (flag) b.Set(flag, true);
		if (flag2) b.Set(flag2, true);
		return item("hsize").Set("width", width).Set("child", std::move(b));
	};
	std::vector<Value> rows;
	rows.push_back(item("input_box").Set("id", "text").Set("lines", std::min(3, target->lines)));
	for (int row = 0; row < 5; row++) {
		std::vector<Value> keys;
		for (int col = 0; col < 10; col++) {
			const std::string id = "k" + std::to_string(row * 10 + col);
			keys.push_back(button(id, "", 45, id.c_str(), row + col ? nullptr : "initial_focus"));
		}
		rows.push_back(line(std::move(keys), 4));
	}
	std::vector<Value> pages = { button("hira", "かな", 72), button("kata", "カナ", 72), button("latin", "英数", 72), button("sign", "記号", 72), button("shift", "", 84, "shift") };
	if (target->lines > 1) pages.push_back(button("enter", "改行", 72));
	rows.push_back(line(std::move(pages), 4));
	rows.push_back(line({ button("left", "◀", 45), button("right", "▶", 45), button("space", "空白", 78), button("bs", "消す", 78), item("hspacer"),
		button("cancel", "取消", 86, nullptr, "close_on_click"), button("done", "決定", 86, nullptr, "close_on_click", "primary") }, 4));
	Value def = Value::MakeDict();
	def.Set("size", Value::MakeArray({ 520, 0 })).Set("content", item("vtile").Set("gap", 6).Set("children", Value::MakeArray(std::move(rows))));

	DialogHost host;
	host.clock = host_.clock;
	host.open = host_.open;
	std::shared_ptr<Dialog> made = std::make_shared<Dialog>(def, std::move(host));
	Dialog* kb = made.get();   // 下の関数は kb 自身が持つので、kb があるあいだだけ動く
	kb->host_.action = [kb](const std::string& id, const Value&) { kb->keyboard_(id); };
	kb->dark_ = dark_;
	Node* text = nullptr;
	for (Node* n : kb->order_) if (n->kind == Kind::Input) text = n;
	text->value = target->value;
	text->caret = target->caret;
	text->anchor = target->anchor;
	text->maxChars = target->maxChars;
	text->showCaret = true;
	auto show = [kb](int page) {
		for (int row = 0; row < 5; row++) {
			std::vector<std::string> c = Chars(KeyPages[page][row]);
			for (int col = 0; col < 10; col++) kb->vars_["k" + std::to_string(row * 10 + col)] = c[col];
		}
		kb->vars_["shift"] = page <= PageKata ? "゛゜小" : page <= PageUpper ? "大/小" : "";
	};
	show(PageHira);
	kb->keyboard_ = [kb, text, show, page = (int)PageHira](const std::string& id) mutable {
		if (id[0] == 'k' && id.size() > 1 && id[1] >= '0' && id[1] <= '9') kb->Insert(*text, kb->vars_[id]);
		else if (id == "hira") show(page = PageHira);
		else if (id == "kata") show(page = PageKata);
		else if (id == "latin") show(page = PageLower);
		else if (id == "sign") show(page = PageSign);
		else if (id == "space") kb->Insert(*text, " ");
		else if (id == "enter") kb->Insert(*text, "\n");
		else if (id == "bs") kb->EraseBefore(*text);
		else if (id == "left") text->MoveTo(PrevChar(text->value, text->caret), false);
		else if (id == "right") text->MoveTo(NextChar(text->value, text->caret), false);
		else if (id == "shift" && (page == PageLower || page == PageUpper)) show(page = page == PageLower ? PageUpper : PageLower);
		else if (id == "shift" && page <= PageKata && text->caret > 0) {
			size_t p = PrevChar(text->value, text->caret);
			std::string to = NextVariant(text->value.substr(p, text->caret - p));
			if (!to.empty()) { text->value.replace(p, text->caret - p, to); text->MoveTo(p + to.size(), false); }
		}
	};

	child_ = made;
	std::weak_ptr<int> alive = alive_;
	// 部品 (target・text) は、それぞれの画面があるあいだ無くならない
	host_.open(made, [this, alive, made, target, text](bool shown) {
		if (alive.expired()) return;
		child_.reset();
		if (!shown || made->Action() != "done" || done_) return;
		target->caret = text->caret;
		target->anchor = text->anchor;
		if (target->value == text->value) return;
		target->value = text->value;
		Notify(*target);
		FlushActions();
	});
}

} } // namespace kzpocket::dialog
