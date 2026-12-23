// LineProcess の確認 (窓は使わない)。自分自身を子として起動する
#include <kzpocket/sdl/LineProcess.h>

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace kzpocket::sdl;

static int failed = 0, checks = 0;
#define CHECK(c) (++checks, (c) ? (void)0 : (void)(++failed, std::printf("NG %d: %s\n", __LINE__, #c)))

static int child(const std::string &mode, const char *arg) {
	if (mode == "echo") {
		std::string s;
		while (std::getline(std::cin, s)) std::cout << s << std::endl;
		return 0;
	}
	if (mode == "exit") {              // 改行の無い最後の行・標準エラー・終了コード
		std::cerr << "warn" << std::endl;
		std::cout << arg << "\nlast" << std::flush;
		return 7;
	}
	if (mode == "flood") {             // 頼まれなくても大量に出す
		for (int i = 0; i < 20000; ++i) std::cout << "line " << i << "\n";
		std::cout << std::flush;
		return 0;
	}
	if (mode == "slow") {              // 少し考えてから、パイプに入りきらない返事をする
		std::string s;
		while (std::getline(std::cin, s)) {
			SDL_Delay(100);
			std::cout << std::string(256 * 1024, 'x') << s << std::endl;
		}
		return 0;
	}
	SDL_Delay(1500);                   // stay: 標準入力が閉じても終わらない
	return 0;
}

template <class F> static bool until(LineProcess &p, F done, int ms = 10000) {
	for (const Uint64 t = SDL_GetTicks(); SDL_GetTicks() - t < (Uint64)ms; SDL_Delay(1)) {
		p.poll();
		if (done()) return true;
	}
	return false;
}

int main(int argc, char **argv) {
	if (argc > 2 && !std::strcmp(argv[1], "--child")) return child(argv[2], argc > 3 ? argv[3] : "");
	const std::string self = argv[0];
	// 止まる不具合のときも、試験は失敗で終わらせる
	std::thread([] {
		std::this_thread::sleep_for(std::chrono::seconds(60));
		std::printf("timeout\n");
		std::fflush(stdout);
		std::_Exit(1);
	}).detach();
	std::vector<std::string> lines, errors;
	int code = -1, exits = 0;
	std::string err;
	LineProcess p;
	p.onLine = [&](const std::string &s) { lines.push_back(s); };
	p.onErrorLine = [&](const std::string &s) { errors.push_back(s); };
	p.onExit = [&](int c) { code = c; ++exits; };
	auto run = [&](std::vector<std::string> a) {
		lines.clear(); errors.clear(); code = -1; exits = 0;
		a.insert(a.begin(), {self, "--child"});
		return p.start(a, err);
	};

	CHECK(!p.send("x"));
	CHECK(!p.start({}, err) && !err.empty());
	err.clear();
	CHECK(!p.start({self + ".none"}, err) && !err.empty() && !p.running());

	// 往復。空の行、大きい行 (パイプに入りきらない)
	CHECK(run({"echo"}));
	const std::string big(3000000, 'a');
	CHECK(p.send("あいう") && p.send("") && p.send(big));
	CHECK(until(p, [&] { return lines.size() == 3; }));
	CHECK(lines.size() == 3 && lines[0] == "あいう" && lines[1].empty() && lines[2] == big);
	CHECK(p.close() && !p.running() && exits == 0 && !p.send("x"));

	// 子が前の行を処理している間に次を送っても止まらない
	CHECK(run({"slow"}));
	for (int i = 1; i <= 4; ++i) {
		CHECK(p.send(std::to_string(i)));
		until(p, [] { return false; }, 20);
	}
	CHECK(until(p, [&] { return lines.size() == 4; }));
	for (size_t i = 0; i < lines.size(); ++i) CHECK(lines[i] == std::string(256 * 1024, 'x') + std::to_string(i + 1));
	CHECK(p.close());

	// 自分で終わる子
	CHECK(run({"exit", "a b\"c"}));
	CHECK(until(p, [&] { return exits > 0; }));
	CHECK((lines == std::vector<std::string>{"a b\"c", "last"}) && errors == std::vector<std::string>{"warn"});
	CHECK(code == 7 && exits == 1 && !p.running());
	p.poll();
	CHECK(exits == 1);

	// 終わる前に出した行を落とさない
	CHECK(run({"flood"}));
	CHECK(until(p, [&] { return exits > 0; }));
	CHECK(lines.size() == 20000 && lines.back() == "line 19999");

	// 読まずに閉じても、子は書き込みで止まらない
	CHECK(run({"flood"}));
	CHECK(p.close(5000));

	// 知らせた先で閉じる / 起動し直す
	CHECK(run({"flood"}));
	p.onLine = [&](const std::string &s) { lines.push_back(s); p.close(5000); };
	CHECK(until(p, [&] { return !lines.empty(); }) && lines.size() == 1 && !p.running());
	p.onLine = [&](const std::string &s) {
		lines.push_back(s);
		if (s == "line 0") p.start({self, "--child", "exit", "second"}, err);
	};
	CHECK(run({"flood"}));
	CHECK(until(p, [&] { return exits > 0; }));
	CHECK((lines == std::vector<std::string>{"line 0", "second", "last"}));

	// 子が終わったあとに送り続けても落ちない (Linux / macOS では、壊れたパイプへの書き込みがシグナルになる)
	p.onLine = [&](const std::string &s) { lines.push_back(s); };
	CHECK(run({"exit", "x"}));
	SDL_Delay(300);
	for (int i = 0; i < 50; ++i) p.send(std::string(4000, 'x'));
	CHECK(until(p, [&] { return exits > 0; }) && code == 7);

	// 終わらない子は待つ時間だけ待って手放す
	CHECK(run({"stay"}));
	const Uint64 t = SDL_GetTicks();
	CHECK(!p.close(200));
	CHECK(SDL_GetTicks() - t < 1000 && !p.running());

	std::printf("%d checks, %d failed\n", checks, failed);
	return failed != 0;
}
