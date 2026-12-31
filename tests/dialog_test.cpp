// 定義から組み立てる入力画面 (kzpocket_dialog) の確認。本物の PocketJS で 1 枚描くところまで通す。
// ScreenHost::run を省いて、呼んだスレッドで動かす経路も兼ねる
#include <kzpocket/dialog/Dialog.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace kzpocket::dialog;
static int bad = 0;
#define CK(x) do { bool ok_ = (x); printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); if (!ok_) bad++; } while (0)
// 1 文字 = 1 つの四角
struct BoxText : kzpocket::ShapedTextSource {
	bool ShapeLine(const std::string& s, int px, ShapedLine& out) override
	{
		out.ascent = px * 0.8f; out.descent = px * 0.2f;
		for (size_t i = 0; i < s.size(); i++) if (((unsigned char)s[i] & 0xc0) != 0x80) { out.glyphs.push_back({ 1, 0, out.width, 0, px * 0.5f, (uint32_t)i }); out.width += px * 0.5f; }
		return true;
	}
	bool RenderGlyph(int, uint32_t, int px, bool, GlyphBitmap& out) override
	{
		out.width = std::max(1, px / 3); out.height = px / 2; out.top = px / 2; out.pixels.assign((size_t)out.width * out.height, 255);
		return true;
	}
};
struct M : TextMeasure {
	int Width(const std::string& s, int, bool) override { return (int)s.size() * 6; }
	std::vector<std::string> Wrap(const std::string& s, int, bool, int) override { return { s }; }
	int LineHeight(int) override { return 18; }
};
static Value D(const char* t) { return Value::MakeDict().Set("type", t); }
static Value Def() { return Value::MakeDict().Set("size", Value::MakeArray({ 400, 0 })).Set("content", D("vtile").Set("children", Value::MakeArray({
	D("input_box").Set("id", "a").Set("text", "x").Set("initial_focus", true), D("checkbox").Set("id", "c").Set("value", true), D("button").Set("id", "ok").Set("text", "OK").Set("primary", true).Set("close_on_click", true) }))); }
struct Run {
	std::vector<std::string> acts; std::shared_ptr<Dialog> child; std::function<void(bool)> closed; int opens = 0;
	std::unique_ptr<Dialog> d;
	Run() { DialogHost h; h.action = [this](const std::string& i, const Value& v) { acts.push_back(i + "=" + v.Text()); };
		h.open = [this](std::shared_ptr<Dialog> c, std::function<void(bool)> f) { child = c; closed = f; opens++; };
		d.reset(new Dialog(Def(), h)); Draw(*d); }
	static void Draw(Dialog& x) { static M m; Frame f; x.Layout(1280, 720, 1, false, m, f); }
	std::string A() { std::map<std::string, Value> v; std::map<std::string, int> i; d->GetValues(v, i); return v["a"].Text(); }
};
// 画面の枠の左上。halign / valign の指定どおりの端に寄るか
static bool At(const char* h, const char* v, int wantX, int wantY)
{
	Value def = Def(); if (h) def.Set("halign", h); if (v) def.Set("valign", v);
	static M m; Frame f; Dialog d(def, DialogHost()); d.Layout(1280, 720, 1, false, m, f);
	const Group& g = f.groups[0];
	const int x = wantX < 0 ? 16 : wantX > 0 ? 1280 - g.w - 16 : (1280 - g.w) / 2, y = wantY < 0 ? 16 : wantY > 0 ? 720 - g.h - 16 : (720 - g.h) / 2;
	return g.x == x && g.y == y;
}
int main()
{
	CK(At(nullptr, nullptr, 0, 0)); CK(At("left", nullptr, -1, 0)); CK(At("right", "top", 1, -1)); CK(At("center", "bottom", 0, 1));
	{ Run r; r.d->OpenKeyboard(); CK(r.opens == 1 && r.child && !r.d->Done()); Run::Draw(*r.child);
	  r.child->OnKey(Key::Ok); r.child->FlushActions(); CK(r.A() == "x"); CK(r.acts.empty());
	  CK(r.child->OnPad(PadButton::Start)); CK(r.child->Done()); auto f = r.closed; r.closed = nullptr; f(true); CK(r.A() == "xあ"); CK(r.acts.size() == 1 && r.acts[0] == "a=xあ");
	  r.child.reset(); r.d->OpenKeyboard(); r.child->OnCloseRequest(); r.closed(true); CK(r.A() == "xあ" && r.acts.size() == 1);
	  r.d->OpenKeyboard(); r.child->Close("done"); r.closed(true); CK(r.acts.size() == 1); }
	{ Run r; r.d->OpenKeyboard(); r.d->Close("bye"); CK(r.child->Done() && r.child->Action().empty()); r.closed(true); CK(r.A() == "x" && r.acts.empty() && r.d->Action() == "bye"); }
	{ Run r; r.d->OpenKeyboard(); auto c = r.child; auto f = r.closed; r.d.reset(); CK(c->Done()); f(true); f = nullptr; r.closed = nullptr; r.child.reset(); CK(c.use_count() == 1); }
	{ Run r; r.d->OpenKeyboard(); r.closed(false); CK(r.A() == "x"); }
	{ Dialog d(Def(), DialogHost()); Run::Draw(d); d.OpenKeyboard(); d.Idle(); d.FlushActions(); d.OnKey(Key::Ok); CK(d.Done() && d.Action() == "ok"); }
	{ std::string e; try { Dialog d(Value::MakeDict().Set("content", D("zz")), DialogHost()); } catch (const DialogError& x) { e = x.what(); } CK(e == "PocketDialog: unknown widget type 'zz'"); }
	{ Dialog a(Def(), DialogHost()), b(Def(), DialogHost()); Run::Draw(a); Run::Draw(b); a11y::snapshot x, y; CK(a.A11yTree(x) && b.A11yTree(y)); bool dup = false; for (auto& p : x.nodes) for (auto& q : y.nodes) dup |= p.id == q.id; CK(!dup && x.nodes.size() > 3); }
	CK(Value(2.0).Int() == 2 && Value("0.5").Truthy() == false && Value("").Number() == 0 && Value(0.1 + 0.2).Text() == "0.3");
	{
		std::ifstream in(DIALOG_PKB, std::ios::binary);
		ScreenHost h;
		h.package.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		auto text = std::make_shared<BoxText>();
		CK(text->LineWidth("abc", 10) == 15 && text->LineWidth("", 10) == 0);
		h.text = text;
		DialogHost dh;
		Dialog d(Def(), dh);
		Screen s(d, std::move(h));
		s.Resize(1280, 720, 1.0f, false);
		CK(s.Update() && s.Pixels());
		Composer c;
		CK(c.Prepare(s, d, true) && c.Bounds().w >= 400 && c.Bounds().h > 50);
		const size_t n = (size_t)c.Bounds().w * c.Bounds().h;
		std::vector<uint32_t> argb(n), rgba(n);
		c.Draw(s, d, argb.data());
		CK(!c.Prepare(s, d, false));
		c.Draw(s, d, rgba.data(), Composer::Format::Rgba);
		size_t wrong = 0; bool varied = false;
		for (size_t i = 0; i < n; i++) {
			const uint8_t* b = (const uint8_t*)&rgba[i];
			if (argb[i] != ((uint32_t)b[3] << 24 | (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]) || b[3] != 255) wrong++;
			varied |= argb[i] != argb[n / 2];
		}
		CK(wrong == 0 && varied);
		c.Reset();
		CK(c.Prepare(s, d, false));
		CK(!s.Update());                       // 変わっていなければ描き直さない
		d.OnText("z");
		CK(s.Update());
	}
	for (int own = 0; own < 2; own++) { DialogHost h; if (own) h.realText = [](double v) { char b[32]; snprintf(b, 32, "%.15g", v); return std::string(b); };
	  Dialog d(Value::MakeDict().Set("content", D("slider").Set("id", "s").Set("min", 0).Set("max", 1).Set("step", 0.5).Set("initial", 0.5).Set("value_var", "v").Set("initial_focus", true)), h);
	  CK(d.GetVar("v") == "0.5");   // 動かす前から入っている
	  Dialog before(Value::MakeDict().Set("content", D("vtile").Set("children", Value::MakeArray({ D("label").Set("text_var", "v"),
		D("slider").Set("id", "s").Set("max", 10).Set("initial", 3).Set("value_var", "v") }))), h);
	  CK(before.GetVar("v") == "3");   // 同じ変数の label が前にあっても
	  Run::Draw(d); d.OnKey(Key::Left); CK(d.GetVar("v") == (own ? "0" : "+0.0")); }
	{ Dialog* p = nullptr; int calls = 0; DialogHost h; h.drawItem = [&](const std::string&, int, int w, int hh, std::vector<uint8_t>& a) { a.assign((size_t)w * hh, 200); if (++calls == 1) p->SetOptions("l", { "x", "y" }); return true; };
	  Dialog d(Value::MakeDict().Set("content", D("select_list").Set("id", "l").Set("height", 90).Set("draw_items", true).Set("options", Value::MakeArray({ "a", "b", "c" }))), h); p = &d;
	  Run::Draw(d); d.Idle(); CK(calls == 1); Run::Draw(d); CK(d.Masks().empty()); d.Idle(); CK(calls == 3); Run::Draw(d); CK(d.Masks().size() == 2); }
	printf("bad %d\n", bad); return bad;
}
