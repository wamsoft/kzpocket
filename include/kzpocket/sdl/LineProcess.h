// kzpocket_sdl: 子プロセスと 1 行ずつやりとりする
//
// 子の標準入力へ 1 行を送り、標準出力・標準エラーに届いた行と終了を受け取る。行の中身 (JSON・番号付きの
// 要求など) は解釈しない。
//
// - スレッドは使わない。poll() を呼んだスレッド (ふつうはメインスレッドの毎フレーム) で、送り残しを送り、
//   届いた行と終了を知らせる。待たない。返事を待っている間は、アプリのループを止めずに poll() を呼び続ける
// - Windows では、コンソールの子を起動しても窓も conhost も出さない
// - 終わらせ方: close() は送り残しを送ってから子の標準入力を閉じ、子が自分で終わるのを待つ。
//   待つ間も出力は読む (子が書き込みで止まらないように)。待っても残れば、止めずに手放す
// - SDL_Quit より先に close() する (デストラクタ任せだと、順番が逆になることがある)
//
// 文字列はすべて UTF-8。
#pragma once

#include <functional>
#include <string>
#include <vector>

struct SDL_IOStream;
struct SDL_Process;

namespace kzpocket::sdl {

class LineProcess {
public:
	using LineFn = std::function<void(const std::string &line)>;

	/// 標準出力の 1 行 (改行は含まない。行末の \r も落とす)
	LineFn onLine;
	/// 標準エラーの 1 行 (ログ用)。空なら読み捨てる
	LineFn onErrorLine;
	/// 子が終わった (届いた行をすべて知らせたあとに 1 回)。close() で終わらせたときは呼ばない
	std::function<void(int exitCode)> onExit;

	LineProcess() = default;
	~LineProcess() { close(); }
	LineProcess(const LineProcess &) = delete;
	LineProcess &operator=(const LineProcess &) = delete;

	/// 起動する (args[0] は実行ファイル)。前の子が残っていれば close() してから。失敗なら false と err
	bool start(const std::vector<std::string> &args, std::string &err);
	/// 1 行を送る (改行は付ける。line に改行を含めない)。送りきれない分は poll() が続きを送る。
	/// 子がいなければ false
	bool send(const std::string &line);
	/// 送り残しを送り、届いた行と終了を知らせる。知らせた先で send() / close() / start() を呼んでよい
	/// (この LineProcess を壊すのは不可)
	void poll();
	/// 終わらせる。waitMs まで待つ。子が自分で終わったら true、残ったので手放したら false
	bool close(int waitMs = 1000);

	bool running() const { return proc_ != nullptr; }

private:
	bool flush();
	static void read(SDL_IOStream *io, std::string &buf);
	void deliver(std::string &buf, bool error, bool rest);
	void release();

	SDL_Process *proc_ = nullptr;
	void *handle_ = nullptr;       ///< Windows: 終了コードを取るためのプロセスのハンドル
	unsigned generation_ = 0;      ///< start / close のたびに増える (知らせている途中で変わったら続きをやめる)
	std::string out_, in_, err_;
};

} // namespace kzpocket::sdl
