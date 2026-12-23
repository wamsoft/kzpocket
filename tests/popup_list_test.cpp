// PopupList の確認 (窓は使わない)
#include <kzpocket/sdl/PopupList.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace kzpocket::sdl;
using R = PopupList::Result;

static int failed = 0, checks = 0;
#define CHECK(c) (++checks, (c) ? (void)0 : (void)(++failed, std::printf("NG %d: %s\n", __LINE__, #c)))

static SDL_Event key(SDL_Keycode k, SDL_Keymod mod = SDL_KMOD_NONE) {
	SDL_Event e{};
	e.type = SDL_EVENT_KEY_DOWN;
	e.key.key = k;
	e.key.mod = mod;
	return e;
}
static SDL_Event wheel(float y) {
	SDL_Event e{};
	e.type = SDL_EVENT_MOUSE_WHEEL;
	e.wheel.y = y;
	return e;
}
static std::vector<PopupList::Item> items(int n) {
	std::vector<PopupList::Item> v;
	for (int i = 0; i < n; ++i) v.push_back({"v" + std::to_string(i), "L" + std::to_string(i)});
	return v;
}

int main() {
	PopupList p([](const std::string &s) { return 8.0f * static_cast<float>(s.size()); });
	const PopupList::Box area{0, 0, 400, 300};
	const auto has = [&](const char *s) { return p.StateJson().find(s) != std::string::npos; };
	const auto press = [&](SDL_Keycode k) { return p.HandleEvent(key(k)); };

	// 閉じているときは何も取らない
	CHECK(p.StateJson() == "null" && press(SDLK_RETURN) == R::Ignored && p.Pick(0) == R::Ignored);
	CHECK(!p.Open("a", {}, "", {0, 0, 100, 28}, area) && !p.IsOpen());

	// 欄の下に、欄の幅で出す
	CHECK(p.Open("a", items(3), "v1", {10, 20, 120, 28}, area));
	CHECK(has("\"box\":[10.00,50.00,120.00,86.00]") && has("\"bar\":[0.00,0.00]"));
	CHECK(has("{\"index\":1,\"label\":\"L1\",\"on\":true,\"cursor\":true}") && has("{\"index\":2,\"label\":\"L2\",\"on\":false,\"cursor\":false}"));
	CHECK(press(SDLK_DOWN) == R::Handled && press(SDLK_DOWN) == R::Handled);   // 端で止まる
	CHECK(press(SDLK_RETURN) == R::Chosen && p.Name() == "a" && p.Value() == "v2" && !p.IsOpen());

	// 下に入らず上が広ければ上。右端からはみ出さない。長い名前には広げる
	CHECK(p.Open("b", {{"x", "abcdefghijabcdefghij"}, {"y", "y"}, {"z", "z"}}, "x", {300, 250, 90, 28}, area));
	CHECK(has("\"box\":[212.00,162.00,188.00,86.00]"));
	CHECK(press(SDLK_ESCAPE) == R::Closed && !p.IsOpen() && p.Value() == "x");

	// 入りきらなければ行を減らし、今の値が見える所から始める
	CHECK(p.Open("c", items(100), "v50", {0, 0, 100, 28}, {0, 0, 400, 100}));
	CHECK(has("\"box\":[0.00,30.00,100.00,60.00]") && has("\"index\":49") && has("\"index\":50") && !has("\"index\":51"));
	CHECK(press(SDLK_HOME) == R::Handled && has("\"index\":0,") && press(SDLK_UP) == R::Handled && has("\"index\":0,"));
	CHECK(press(SDLK_PAGEDOWN) == R::Handled && has("\"index\":2,\"label\":\"L2\",\"on\":false,\"cursor\":true"));
	CHECK(press(SDLK_END) == R::Handled && has("\"index\":99") && has("\"index\":98"));
	CHECK(p.HandleEvent(wheel(1)) == R::Handled && has("\"index\":95") && has("\"index\":96") && !has("\"index\":97"));
	CHECK(p.HandleEvent(wheel(-0.2f)) == R::Handled && has("\"index\":95") && !has("\"index\":97"));   // 1 行に満たない分は貯める
	CHECK(p.HandleEvent(wheel(-0.2f)) == R::Handled && has("\"index\":97"));
	CHECK(p.Pick(100) == R::Handled && p.Pick(-1) == R::Handled && p.IsOpen());
	CHECK(p.Pick(7) == R::Chosen && p.Value() == "v7");

	// とても狭くても 1 行は出し、範囲の上端より上へは出ない
	CHECK(p.Open("d", items(5), "", {0, 0, 50, 28}, {0, 0, 40, 20}));
	CHECK(has("\"box\":[0.00,0.00,40.00,34.00]"));

	// 今の値が一覧に無い: Enter では選ばれない。上で末尾、下で先頭
	CHECK(p.Open("e", items(4), "none", {0, 0, 50, 28}, area));
	CHECK(press(SDLK_RETURN) == R::Handled && p.IsOpen() && press(SDLK_UP) == R::Handled && has("\"index\":3,\"label\":\"L3\",\"on\":false,\"cursor\":true"));
	CHECK(p.Open("e", items(4), "none", {0, 0, 50, 28}, area));
	CHECK(press(SDLK_DOWN) == R::Handled && press(SDLK_RETURN) == R::Chosen && p.Value() == "v0");

	// 修飾キーだけでは閉じない。ショートカットは閉じてアプリへ通す
	CHECK(p.Open("f", items(2), "v0", {0, 0, 50, 28}, area));
	CHECK(p.HandleEvent(key(SDLK_LCTRL, SDL_KMOD_LCTRL)) == R::Ignored && p.IsOpen());
	CHECK(p.HandleEvent(key(SDLK_S, SDL_KMOD_LCTRL)) == R::Ignored && !p.IsOpen());

	// 打った文字は通さない。窓の大きさが変わったら閉じる
	CHECK(p.Open("g", {{"q", "\"\\\n"}}, "q", {0, 0, 50, 28}, area));
	CHECK(has("\"label\":\"\\\"\\\\\\u000a\""));
	SDL_Event e{};
	e.type = SDL_EVENT_TEXT_INPUT;
	CHECK(p.HandleEvent(e) == R::Handled && press(SDLK_A) == R::Handled && p.IsOpen());
	e.type = SDL_EVENT_WINDOW_RESIZED;
	CHECK(p.HandleEvent(e) == R::Ignored && !p.IsOpen());

	std::printf("%d checks, %d failed\n", checks, failed);
	return failed != 0;
}
