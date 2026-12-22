// LineEdit と TextFieldInput の確認 (窓は使わない)。KZPOCKET_BUILD_TESTS=ON で作り、ctest か直に動かす
#include <kzpocket/sdl/LineEdit.h>
#include <kzpocket/sdl/TextFieldInput.h>

#include <cstdio>
#include <string>

using namespace kzpocket::sdl;
using M = LineEdit::Motion;
using R = TextFieldInput::Result;

static int failed = 0, checks = 0;
#define CHECK(c) (++checks, (c) ? (void)0 : (void)(++failed, std::printf("NG %d: %s\n", __LINE__, #c)))

static size_t clusters(const std::string &s) {
	size_t n = 0;
	for (size_t i = 0; i < s.size(); i = LineEdit::Next(s, i)) ++n;
	return n;
}

static void lineEdit() {
	LineEdit e;
	e.SetText("あいう");
	CHECK(e.Caret() == 9);
	e.Move(M::Left, false);
	CHECK(e.Caret() == 6);
	CHECK(e.Insert("X"));
	CHECK(e.Text() == "あいXう");
	CHECK(e.Backspace());
	CHECK(e.Delete());
	CHECK(e.Text() == "あい");
	CHECK(!e.Delete());

	// 1 文字として扱うもの
	CHECK(clusters("か\xE3\x82\x99") == 1);                                            // か + 結合濁点
	CHECK(clusters("葛\xF3\xA0\x84\x80") == 1);                                        // 異体字セレクタ
	CHECK(clusters("\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8") == 2);   // 国旗 2 つ
	CHECK(clusters("\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7") == 1);               // ZWJ の絵文字
	CHECK(clusters("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD" "a") == 2);                      // 肌の色
	e.SetText("\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8");
	e.Backspace();
	CHECK(e.Text() == "\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5");
	e.SetText("か\xE3\x82\x99");
	e.SetCaret(3, false);                                                                // 途中には止まらない
	CHECK(e.Caret() == 0);

	// 選択
	e.SetText("abc def");
	e.Move(M::Home, false);
	e.Move(M::Right, true);
	e.Move(M::Right, true);
	CHECK(e.SelectedText() == "ab");
	e.Move(M::Right, false);
	CHECK(e.Caret() == 2 && !e.HasSelection());
	e.SelectAll();
	CHECK(e.Insert("z") && e.Text() == "z");

	// 語
	e.SetText("東京タワーへ行くabc 12");
	e.SelectWord(6);
	CHECK(e.SelectedText() == "タワー");
	e.SelectWord(e.Text().size());
	CHECK(e.SelectedText() == "12");
	e.Move(M::Home, false);
	e.Move(M::WordRight, false);
	CHECK(e.Caret() == 6);
	e.Move(M::End, false);
	e.Move(M::WordLeft, false);
	e.Backspace(true);
	CHECK(e.Text() == "東京タワーへ行く12");

	// 改行・タブ・制御文字
	e.SetText("");
	e.Insert("a\r\nb\tc\x01" "d");
	CHECK(e.Text() == "a b cd");
	CHECK(!e.Insert("\x01"));

	// 元に戻す: 続けて打った分は 1 回
	e.SetText("");
	e.Insert("a"); e.Insert("b"); e.Insert("c");
	e.Backspace(); e.Backspace();
	CHECK(e.Text() == "a");
	CHECK(e.Undo() && e.Text() == "abc");
	CHECK(e.Undo() && e.Text() == "");
	CHECK(!e.Undo());
	CHECK(e.Redo() && e.Text() == "abc");
	CHECK(e.Redo() && e.Text() == "a");
	CHECK(!e.Redo());
	e.Undo();
	e.Insert("Z");
	CHECK(!e.Redo());
}

static R key(TextFieldInput &f, SDL_Keycode k, SDL_Keymod mod = SDL_KMOD_NONE) {
	SDL_Event e{};
	e.type = SDL_EVENT_KEY_DOWN;
	e.key.key = k;
	e.key.mod = mod;
	return f.HandleEvent(e);
}
static R text(TextFieldInput &f, const char *s) {
	SDL_Event e{};
	e.type = SDL_EVENT_TEXT_INPUT;
	e.text.text = s;
	return f.HandleEvent(e);
}
static R editing(TextFieldInput &f, const char *s, int start, int length) {
	SDL_Event e{};
	e.type = SDL_EVENT_TEXT_EDITING;
	e.edit.text = s;
	e.edit.start = start;
	e.edit.length = length;
	return f.HandleEvent(e);
}
static void mouseDown(TextFieldInput &f, int clicks) {
	SDL_Event e{};
	e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	e.button.button = SDL_BUTTON_LEFT;
	e.button.clicks = static_cast<Uint8>(clicks);
	f.HandleEvent(e);
}
static bool has(const std::string &s, const char *part) { return s.find(part) != std::string::npos; }

static void fieldInput() {
	// 1 文字 10 px で測る
	TextFieldInput f(nullptr, [](const std::string &s) { return 10.0f * static_cast<float>(clusters(s)); });
	const TextFieldInput::Box box{100, 50, 50, 20};
	CHECK(f.StateJson() == "null");
	CHECK(text(f, "x") == R::Ignored);

	mouseDown(f, 1);
	f.Press("a", "あいうえお", box, 24);
	CHECK(!f.Update(1));
	CHECK(f.Focused("a"));
	CHECK(has(f.StateJson(), "\"caret\":20.00"));
	f.Drag(41);
	CHECK(has(f.StateJson(), "\"sel\":[20.00,20.00]"));
	CHECK(text(f, "\"") == R::Changed);
	CHECK(f.Text() == "あい\"お");
	CHECK(has(f.StateJson(), "\"text\":\"あい\\\"お\""));

	// 変換中: 文字は挟んで見せるだけ。キーは IME のもの
	CHECK(editing(f, "かな", 1, 1) == R::Handled);
	CHECK(has(f.StateJson(), "\"pre\":[30.00,20.00],\"clause\":[40.00,10.00]"));
	CHECK(key(f, SDLK_RETURN) == R::Handled && key(f, SDLK_BACKSPACE) == R::Handled);
	CHECK(f.Text() == "あい\"お");
	CHECK(text(f, "仮名") == R::Changed);
	CHECK(f.Text() == "あい\"仮名お" && !f.Composing());

	// 選んでから変換を始めると、選んだ所が置き換わる。取り消しても元には戻る
	key(f, SDLK_HOME);
	key(f, SDLK_RIGHT, SDL_KMOD_LSHIFT);
	CHECK(editing(f, "ん", -1, -1) == R::Changed);
	CHECK(f.Text() == "い\"仮名お");
	CHECK(editing(f, "", 0, 0) == R::Handled);
	CHECK(!f.Composing());

	// 横のスクロール: カーソルが必ず欄の中にある
	key(f, SDLK_END);
	text(f, "123456789");
	CHECK(has(f.StateJson(), "\"caret\":140.00,\"scroll\":92.00"));
	key(f, SDLK_HOME);
	CHECK(has(f.StateJson(), "\"scroll\":0.00"));

	// 2 回・3 回押し
	f.SetText("abc 日本");
	mouseDown(f, 2);
	f.Press("a", "", box, 12);
	CHECK(has(f.StateJson(), "\"sel\":[0.00,30.00]"));
	mouseDown(f, 3);
	f.Press("a", "", box, 12);
	CHECK(has(f.StateJson(), "\"sel\":[0.00,60.00]"));

	CHECK(key(f, SDLK_RETURN) == R::Submit);
	CHECK(key(f, SDLK_ESCAPE) == R::Cancel);
	CHECK(key(f, SDLK_TAB) == R::Next && key(f, SDLK_TAB, SDL_KMOD_LSHIFT) == R::Prev);
	CHECK(key(f, SDLK_F5) == R::Ignored);
	CHECK(key(f, SDLK_Q) == R::Handled);

	// 別の欄へ移る・欄の外を押す
	mouseDown(f, 1);
	f.Press("b", "別", box, 0);
	CHECK(!f.Update(1) && f.Focused("b") && f.Text() == "別");
	mouseDown(f, 1);
	CHECK(f.Update(1) && !f.Focused());
	f.Focus("c", "xyz");
	CHECK(has(f.StateJson(), "\"sel\":[0.00,30.00]"));
}

int main() {
	lineEdit();
	fieldInput();
	std::printf("%d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
