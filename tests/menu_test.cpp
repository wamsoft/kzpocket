// メニュー (kzpocket_dialog の Menu.h) の確認。配置と操作、読み上げの木、本物の PocketJS で描いて合成するところまで
#include <kzpocket/dialog/Menu.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>

using namespace kzpocket::dialog;
static int bad = 0;
#define CK(x) do { bool ok_ = (x); printf("%s %s\n", ok_ ? "ok  " : "FAIL", #x); if (!ok_) bad++; } while (0)

struct BoxText : kzpocket::ShapedTextSource {   // 1 文字 = 1 つの四角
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

struct Tree {
	std::vector<std::unique_ptr<MenuNode>> all;
	MenuNode* Add(MenuNode* parent, const char* caption)
	{
		all.emplace_back(new MenuNode);
		MenuNode* n = all.back().get();
		n->id = (int)all.size(); n->caption = caption; n->parent = parent;
		if (parent) parent->children.push_back(n);
		return n;
	}
};
struct Run {
	Tree t; Menu m; MenuKeys keys; std::vector<std::string> log;
	MenuNode *root, *file, *open, *recent, *a, *off, *size, *s1, *s2, *help;
	Run()
	{
		root = t.Add(nullptr, "");
		file = t.Add(root, "ファイル(&F)"); open = t.Add(file, "開く(&O)...\tCtrl+O"); t.Add(file, "-"); recent = t.Add(file, "最近(&R)"); a = t.Add(recent, "A && B"); off = t.Add(file, "Off"); off->enabled = false;
		size = t.Add(root, "&Size"); s1 = t.Add(size, "100%"); s2 = t.Add(size, "200%"); s1->radio = s2->radio = s1->checked = true;
		help = t.Add(root, "&Help");
		open->key = 'o'; open->mods = MenuKeys::Ctrl;
		m.onChoose = [this](MenuNode& n) { log.push_back(MenuCaption(n, nullptr)); };
		keys.onShortcut = [this](MenuNode& n) { log.push_back("key " + MenuCaption(n, nullptr)); };
		m.SetRoot(root); Draw();
	}
	void Draw(int w = 1280, int h = 720) { static M mm; Frame f; m.Layout(w, h, 1, false, mm, f); }
	std::string Take() { std::string s; for (auto& l : log) s += l + ";"; log.clear(); return s; }
	MenuKeys::Result Down(MenuKeys::Kind kind, int key = 0, int mods = 0, const char* letter = "", bool repeat = false) { MenuKeys::Press p; p.kind = kind; p.key = key; p.mods = mods; p.letter = letter; p.repeat = repeat; auto r = keys.Down(m, p); Draw(); return r; }
	MenuKeys::Result Go(Key k, bool repeat = false) { MenuKeys::Press p; p.kind = MenuKeys::Kind::Move; p.move = k; p.repeat = repeat; auto r = keys.Down(m, p); Draw(); return r; }
	size_t Depth() const { return m.Shape().popups.size(); }
};
using K = MenuKeys::Kind;
using R = MenuKeys::Result;

int main()
{
	{ Run r; std::string right; CK(MenuCaption(*r.open, &right) == "開く..." && right == "Ctrl+O"); CK(MenuCaption(*r.a, nullptr) == "A & B" && MenuCaption(*r.size, nullptr) == "Size"); }
	{ Run r; CheckMenuNode(*r.s2, true); CK(r.s2->checked && !r.s1->checked); r.s1->group = 1; CheckMenuNode(*r.s1, true); CK(r.s1->checked && r.s2->checked); }
	// マウス
	{ Run r; const Area bar = r.m.Shape().bar; CK(bar.w == 1280 && bar.h == 20 && r.m.BarShown() && !r.m.Active());
	  CK(!r.m.Move(5, 300) && !r.m.Press(5, 300) && r.m.Move(5, 5)); CK(r.m.Press(5, 5)); r.Draw(); CK(r.Depth() == 1);
	  const Area p = r.m.Shape().popups[0]; CK(p.x == 0 && p.y == bar.h - 1);
	  r.m.Release(5, 5); CK(r.m.Active()); r.m.Move(p.x + 40, p.y + 8); r.m.Press(p.x + 40, p.y + 8); r.m.Release(p.x + 40, p.y + 8); CK(r.Take() == "開く...;" && !r.m.Active()); }
	{ Run r; r.m.Press(5, 5); r.Draw(); const Area p = r.m.Shape().popups[0]; r.m.Release(p.x + 40, p.y + p.h - 8); CK(r.Take().empty() && r.m.Active()); CK(r.m.Press(900, 500) && !r.m.Active()); }
	{ Run r; r.m.Tick(1000); r.m.Press(5, 5); r.Draw(); const Area p = r.m.Shape().popups[0]; r.m.Move(p.x + 40, p.y + 2 + 21 + 7 + 10); r.Draw(); CK(r.Depth() == 1); r.m.Tick(1399); r.Draw(); CK(r.Depth() == 1); r.m.Tick(1400); r.Draw(); CK(r.Depth() == 2); }
	// キー
	{ Run r; CK(r.Down(K::Alt) == R::Pass && r.keys.AltUp(r.m) && r.m.Active()); r.Draw(); CK(r.Go(Key::Right) == R::Took); r.Go(Key::Down); CK(r.Depth() == 1); r.Go(Key::Down); r.Go(Key::Ok); CK(r.Take() == "200%;" && !r.m.Active()); }
	{ Run r; r.Down(K::Alt); r.Down(K::Other, 'x', MenuKeys::Alt, "x"); CK(!r.keys.AltUp(r.m) && !r.m.Active()); r.Down(K::Alt); r.keys.Interrupt(); CK(!r.keys.AltUp(r.m)); }
	{ Run r; CK(r.Down(K::Other, 'f', MenuKeys::Alt, "f") == R::Took && r.Depth() == 1); CK(r.Down(K::Other, 'r', 0, "r") == R::Took && r.Depth() == 2); r.Go(Key::Back); r.Go(Key::Back); r.Go(Key::Back); CK(!r.m.Active()); CK(r.Down(K::Other, 'z', MenuKeys::Alt, "z") == R::Pass); }
	{ Run r; CK(r.Down(K::Other, 'o', MenuKeys::Ctrl, "o") == R::Shortcut && r.Take() == "key 開く...;"); CK(r.Down(K::Other, 'o', MenuKeys::Ctrl, "o", true) == R::Shortcut && r.Take().empty()); CK(r.Down(K::Other, 'o', 0, "o") == R::Pass); r.file->enabled = false; CK(!r.open->Reachable()); }
	{ Run r; r.Down(K::F10); CK(r.m.Active()); r.Go(Key::Ok, true); CK(r.Depth() == 0); r.Go(Key::Ok); CK(r.Depth() == 1); r.Down(K::F10); CK(!r.m.Active()); }
	// 隠したバー
	{ Run r; r.root->visible = false; r.Draw(); CK(!r.m.Shown() && r.Down(K::F10) == R::Pass); CK(r.Down(K::Other, 'o', MenuKeys::Ctrl) == R::Shortcut); r.keys.barKey = 'm';
	  CK(r.Down(K::Other, 'm', MenuKeys::Shift) == R::Pass && r.Down(K::Other, 'm') == R::Took && r.m.Active() && r.m.Animating()); r.m.Tick(1); r.m.Tick(500); r.Draw(); CK(!r.m.Animating() && r.m.Shape().bar.y == 0); r.Down(K::Other, 'm'); CK(!r.m.Shown());
	  CK(MenuPull::AtEdge(r.m, 31, 1) && !MenuPull::AtEdge(r.m, 32, 1)); MenuPull p; p.Begin(100, 5, 1000); using S = MenuPull::Step;
	  CK(p.Move(102, 15, 1, 1200) == S::Wait && !p.Expired(1300) && p.Expired(1450)); CK(p.Move(105, 29, 1, 1210) == S::Open && p.Move(124, 10, 1, 1210) == S::GiveBack && p.Move(130, 30, 1, 1210) == S::GiveBack); }
	// ポップアップ、項目が消える
	{ Run r; r.m.Popup(*r.size, 1270, 710, 0); r.Draw(); const Area p = r.m.Shape().popups[0]; CK(p.x + p.w == 1280 && p.y + p.h == 710); r.Go(Key::Down); r.Go(Key::Ok); CK(r.Take() == "100%;"); r.m.Popup(*r.size, 1, 1, 0); r.m.Leaving(*r.size); CK(!r.m.Active()); }
	{ Tree t; MenuNode* top = t.Add(nullptr, ""); for (int i = 0; i < 60; i++) t.Add(top, std::to_string(i).c_str()); Menu m; int got = -1; m.onChoose = [&](MenuNode& n) { got = std::stoi(n.caption); }; M mm; Frame f; m.Popup(*top, 0, 0, 0); m.Layout(400, 300, 1, false, mm, f); CK(m.Shape().popups[0].h == 300); m.OnKey(Key::End); m.Layout(400, 300, 1, false, mm, f); m.OnKey(Key::Ok); CK(got == 59); }
	// 読み上げ
	{ Run r; a11y::snapshot x; CK(r.m.A11yTree(x) && x.nodes.size() == 5 && x.nodes[1].role == a11y::role::menu_bar && x.nodes[2].name == "ファイル" && x.nodes[2].access_key == "F" && (x.nodes[2].states & a11y::state::has_popup));
	  r.m.A11yPerform(x.nodes[2].id, a11y::action::click); r.Draw(); a11y::snapshot y; r.m.A11yTree(y); const a11y::node* o = nullptr; for (auto& n : y.nodes) if (n.name == "開く...") o = &n; CK(o && o->shortcut == "Ctrl+O" && o->bounds.right > o->bounds.left); r.m.A11yPerform(o->id, a11y::action::click); CK(r.Take() == "開く...;"); }
	// 高さを先に測る。描いて合成する
	{
		Run r; std::ifstream in(DIALOG_PKB, std::ios::binary); ScreenHost h;
		h.package.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()); h.text = std::make_shared<BoxText>();
		Screen s(r.m, std::move(h));
		CK(!r.m.KnowsBar(1.5f)); r.m.MeasureOnly(true); s.Resize(64, 64, 1.5f, false); s.Update(); r.m.MeasureOnly(false); r.m.Touch();
		CK(r.m.KnowsBar(1.5f) && r.m.BarHeight(1280, 1.5f) >= 29 && r.m.BarHeight(100, 1.5f) > r.m.BarHeight(1280, 1.5f)); const int tall = r.m.BarHeight(1280, 1.5f);
		r.m.Press(5, 5); s.Resize(1280, 720, 1.5f, false); s.Update(); CK(r.m.Shape().bar.h == tall);
		const Area b = r.m.Bounds(1280, 720); const size_t n = (size_t)b.w * b.h; std::vector<uint32_t> argb(n), rgba(n); r.m.Compose(s, b, argb.data()); r.m.Compose(s, b, rgba.data(), Composer::Format::Rgba);
		size_t wrong = 0, clear = 0, over = 0; for (size_t i = 0; i < n; i++) { const uint8_t* p = (const uint8_t*)&rgba[i]; wrong += argb[i] != ((uint32_t)p[3] << 24 | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]); clear += p[3] == 0; over += p[0] > p[3]; }
		CK(b.x == 0 && b.y == 0 && b.w == 1280 && !wrong && clear && !over && argb[0] >> 24 == 255);
	}
	printf("bad %d\n", bad);
	return bad;
}
