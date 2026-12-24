// TableView の確認 (窓は使わない)。引数 bench で 10 万行の速さを出す
#include <kzpocket/sdl/TableView.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace kzpocket::sdl;
using Rows = std::vector<std::vector<std::string>>;

static int failed = 0, checks = 0;
#define CHECK(c) (++checks, (c) ? (void)0 : (void)(++failed, std::printf("NG %d: %s\n", __LINE__, #c)))

static bool key(TableView &t, SDL_Keycode k, SDL_Keymod mod = SDL_KMOD_NONE) {
	SDL_KeyboardEvent e{};
	e.key = k;
	e.mod = mod;
	return t.HandleKey(e);
}
static std::string joined(const std::vector<std::string> &v) {
	std::string s;
	for (const auto &l : v) s += l;
	return s;
}
static size_t count(const std::string &s, const char *what) {
	size_t n = 0;
	for (size_t i = s.find(what); i != std::string::npos; i = s.find(what, i + 1)) ++n;
	return n;
}
static std::shared_ptr<TableData> sample(size_t n, const std::string &text) {
	Rows rows{{"name", "page", "text"}};
	for (size_t i = 0; i < n; ++i) rows.push_back({"File" + std::to_string(i), std::to_string(i / 3 + 1), text});
	return std::make_shared<TableData>(MakeTable(std::move(rows), true));
}

static void bench() {
	using Clock = std::chrono::steady_clock;
	auto t0 = Clock::now();
	const auto lap = [&](const char *what) {
		const auto now = Clock::now();
		std::printf("%-28s %8.2f ms\n", what, std::chrono::duration<double, std::milli>(now - t0).count());
		t0 = Clock::now();
	};
	std::string text = "no,name,amount,place,note\n";
	for (int i = 0; i < 100000; ++i) {
		text += std::to_string(i) + ",item " + std::to_string(i * 7919 % 100003) + "," + std::to_string(i * 31 % 9973) + ",\"場所, " +
		        std::to_string(i % 47) + "\",この行の説明の文です。折り返しが要るように、すこし長めの文章を入れておきます。番号は " + std::to_string(i) + " です\n";
	}
	std::printf("%.1f MB\n", static_cast<double>(text.size()) / 1e6);
	t0 = Clock::now();
	auto rows = ParseDelimited(text);
	lap("ParseDelimited");
	auto data = std::make_shared<TableData>(MakeTable(std::move(rows), true));
	lap("MakeTable");
	TableView t;
	t.SetSize(1000, 700);
	t.Set(data);
	lap("Set");
	for (int i = 0; i < 100; ++i) t.SetSize(700.0f + static_cast<float>(i), 700);
	lap("SetSize x100");
	t.SetFilter("999");
	lap("SetFilter");
	t.SetFilter("");
	lap("SetFilter (none)");
	size_t bytes = 0;
	for (int i = 0; i < 1000; ++i) {
		t.ScrollBy(0, 3000);
		bytes += t.StateJson().size();
	}
	lap("ScrollBy + StateJson x1000");
	std::printf("state %zu bytes\n", bytes / 1000);
}

int main(int argc, char **argv) {
	if (argc > 1 && std::strcmp(argv[1], "bench") == 0) {
		bench();
		return 0;
	}
	// 読み取り
	CHECK(ParseDelimited("").empty());
	CHECK((ParseDelimited("a,b") == Rows{{"a", "b"}}));
	CHECK((ParseDelimited("\xEF\xBB\xBF" "a,\"b,\"\"c\"\"\",\"d\r\ne\"\r\n\r\nx,\n") == Rows{{"a", "b,\"c\"", "d\ne"}, {""}, {"x", ""}}));
	CHECK((ParseDelimited("a\rb\r") == Rows{{"a"}, {"b"}}));
	CHECK((ParseDelimited("a,b\tc\n", '\t') == Rows{{"a,b", "c"}}));
	CHECK((ParseDelimited("a\"b,\"open") == Rows{{"a\"b", "open"}}));   // 閉じていない " も読み終える

	// 表にする
	TableData d = MakeTable({{"a", "b"}, {"1", "x", "-2.5"}, {"", "3", "10%"}}, true);
	CHECK((d.columns == std::vector<std::string>{"a", "b", ""} && d.rows.size() == 2));
	CHECK((d.number == std::vector<bool>{true, false, true}));
	d = MakeTable({std::vector<std::string>(28, "1")}, false);
	CHECK(d.columns[0] == "A" && d.columns[25] == "Z" && d.columns[26] == "AA" && d.columns[27] == "AB" && d.rows.size() == 1);
	CHECK(MakeTable({}, true).columns.empty());

	// 折り返し
	const std::string s = "「おはよう。今日はよく晴れているね、出かけようか」";
	const auto w = TableView::Wrap(s, 14.0f * 8);
	CHECK(w.size() >= 3 && joined(w) == s);
	for (const auto &l : w) CHECK(TableView::TextWidth(l) <= 14.0f * 8 && l.compare(0, 3, "。") != 0 && l.compare(0, 3, "」") != 0);
	CHECK((TableView::Wrap("alpha beta", TableView::TextWidth("alpha be")) == std::vector<std::string>{"alpha ", "beta"}));
	CHECK(joined(TableView::Wrap("0123456789012345", 40)) == "0123456789012345");
	CHECK((TableView::Wrap("上\r\n\n下", 100) == std::vector<std::string>{"上", "", "下"}));
	CHECK(TableView::Wrap("", 100).size() == 1 && TableView::Wrap("。。。。。。", 14).size() == 6);
	CHECK((TableView::Wrap("a\nb\nc", 100, 2) == std::vector<std::string>{"a", "b…"}));
	CHECK((TableView::Wrap("a\nb", 100, 2) == std::vector<std::string>{"a", "b"}));
	CHECK(TableView::Wrap("\xE3\x81", 100).size() == 1);   // 途中で切れた文字で落ちない

	// 見えている所だけ
	std::string text;
	for (int i = 0; i < 20; ++i) text += "長い文章です";
	TableView t;
	CHECK(!t.Active() && t.StateJson() == "null" && !key(t, SDLK_DOWN) && !t.Bar(true).Visible());
	t.SetSize(700, 500);
	t.Set(sample(1000, text));
	std::string j = t.StateJson();
	const auto has = [&](const char *what) { return j.find(what) != std::string::npos; };
	CHECK(count(j, "\"index\"") > 3 && count(j, "\"index\"") < 20 && has("\"index\":0,") && has("\"total\":1000"));
	CHECK(!t.Bar(false).Visible());   // 長い列を折り返して収める
	t.SetSize(300, 500);
	CHECK(t.Bar(false).Visible() && count(t.StateJson(), "\"title\"") == 3);
	t.SetSize(240, 500);
	t.ScrollBy(1000, 0);
	CHECK(count(t.StateJson(), "\"title\"") == 2 && t.CurrentPlace().x > 0);   // 隠れた列は送らない
	t.SetSize(700, 500);
	CHECK(t.CurrentPlace().x == 0);

	// キー・スクロールバー
	CHECK(key(t, SDLK_END) && (j = t.StateJson(), has("\"index\":999,")) && has("\"progress\":100.00"));
	CHECK(key(t, SDLK_HOME) && t.CurrentPlace().y == 0 && !key(t, SDLK_DOWN, SDL_KMOD_LCTRL));
	CHECK(key(t, SDLK_DOWN) && t.CurrentPlace().y == 60);
	CHECK(!t.PressBar(100, 100) && t.PressBar(690, 480) && t.Dragging() && t.CurrentPlace().y > 10000);
	t.DragBar(690, 0);
	CHECK(t.CurrentPlace().y == 0);
	t.ReleaseBar();
	t.DragBar(690, 480);
	CHECK(t.CurrentPlace().y == 0);

	// 絞り込みと選択
	t.SelectRow(990);
	t.SetFilter("FILE99");   // 大文字小文字は見ない
	CHECK(t.ShownRows() == 11 && t.CurrentPlace().y == 0 && t.HasSelection());   // 99, 990-999
	CHECK(t.SelectedText() == "File990\t331\t" + text + "\n");
	CHECK(key(t, SDLK_UP) && t.SelectedText().compare(0, 7, "File99\t") == 0);
	CHECK(key(t, SDLK_DOWN, SDL_KMOD_LSHIFT) && count(t.SelectedText(), "\n") == 2);
	t.SelectRow(992, true);
	CHECK(count(t.SelectedText(), "\n") == 4 && count(t.StateJson(), "\"sel\":true") == 4);
	t.SelectRow(5);   // 出ていない行は選べない
	CHECK(count(t.SelectedText(), "\n") == 4);
	t.SetFilter("File1");
	CHECK(!t.HasSelection() && t.SelectedText().empty());
	const TableView::Place p = t.CurrentPlace();
	t.Set(nullptr);
	CHECK(!t.Active());
	t.Set(sample(1000, text), p);
	CHECK(t.ShownRows() == 111 && t.Filter() == "File1");
	t.SetFilter("無い");
	t.SelectAll();
	CHECK(t.ShownRows() == 0 && !t.HasSelection() && (j = t.StateJson(), has("\"rows\":[]")));

	// 選んだ行を追う・コピーの引用
	t.Set(sample(1000, "x"));
	t.SelectRow(0);
	for (int i = 0; i < 100; ++i) key(t, SDLK_DOWN);
	CHECK((j = t.StateJson(), has("\"index\":100,")) && has("\"sel\":true"));
	t.Set(std::make_shared<TableData>(MakeTable({{"a\tb", "c\nd", "e\"f"}}, false)));
	t.SelectAll();
	CHECK(t.SelectedText() == "\"a\tb\"\t\"c\nd\"\t\"e\"\"f\"\n");
	CHECK((j = t.StateJson(), has("[[\"a b\"],[\"c\",\"d\"],[\"e\\\"f\"]]")) && has("\"h\":50.00"));
	t.Set(std::make_shared<TableData>());
	CHECK(t.Active() && t.TotalRows() == 0 && !t.StateJson().empty());

	// 押して飛べる行は、番号の列が見えていなくても分かる
	auto l = std::make_shared<TableData>(MakeTable({{"3", text}, {"0", text}, {"", text}}, false));
	l->linkColumn = 0;
	t.Set(l);
	CHECK((j = t.StateJson(), count(j, "\"link\":true") == 2));   // 列と 1 行目
	t.SetSize(100, 300);
	t.ScrollBy(1000, 0);
	CHECK((j = t.StateJson(), count(j, "\"title\"") == 1 && count(j, "\"link\":true") == 1));

	// スクロールバーの寸法
	ScrollBar b;
	b.h = 500;
	b.view = 500;
	b.content = 400;
	CHECK(!b.Visible());
	b.content = 100000;
	CHECK(b.Visible() && b.Thumb() == ScrollBar::kMinThumb && b.ThumbAt() == 0 && b.PosAt(-50) == 0 && b.PosAt(9999) == 99500);
	for (const double pos : {0.0, 1234.0, 50000.0, 99500.0}) {
		b.pos = pos;
		CHECK(std::abs(b.PosAt(b.ThumbAt()) - pos) < 1);
	}

	std::printf("%d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
