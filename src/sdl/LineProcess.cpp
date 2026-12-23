#include "kzpocket/sdl/LineProcess.h"

#include <SDL3/SDL.h>

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace kzpocket::sdl {
namespace {

SDL_IOStream *stream(SDL_Process *p, const char *name) {
	return static_cast<SDL_IOStream *>(SDL_GetPointerProperty(SDL_GetProcessProperties(p), name, nullptr));
}

} // namespace

bool LineProcess::start(const std::vector<std::string> &args, std::string &err) {
	close();
	if (args.empty()) {
		err = "no program to start";
		return false;
	}
	std::vector<const char *> a;
	for (const auto &s : args) a.push_back(s.c_str());
	a.push_back(nullptr);
	const SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char **>(a.data()));
	for (const char *n : {SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,
	                      SDL_PROP_PROCESS_CREATE_STDERR_NUMBER})
		SDL_SetNumberProperty(props, n, SDL_PROCESS_STDIO_APP);
#ifdef _WIN32
	// コンソールを作らせない。ほかの OS では子が切り離されて終了コードを取れなくなるので付けない
	SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
	proc_ = SDL_CreateProcessWithProperties(props);
	if (!proc_) err = SDL_GetError();
	SDL_DestroyProperties(props);
#ifdef _WIN32
	// BACKGROUND で起動した子は、SDL からは終了コードが常に 0 になる
	if (proc_)
		handle_ = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
		                      static_cast<DWORD>(SDL_GetNumberProperty(SDL_GetProcessProperties(proc_), SDL_PROP_PROCESS_PID_NUMBER, 0)));
#endif
	return proc_ != nullptr;
}

bool LineProcess::send(const std::string &line) {
	if (!proc_) return false;
	out_ += line;
	out_ += '\n';
	flush();
	return true;
}

/// 送れるだけ送る。すべて送ったか、もう送れない (子が読むのをやめた) なら true
bool LineProcess::flush() {
	SDL_IOStream *io = stream(proc_, SDL_PROP_PROCESS_STDIN_POINTER);
	size_t n = 0;
	while (io && n < out_.size()) {
		// パイプの空きより大きい書き込みは丸ごと断られることがあるので、小さく分ける
		const size_t w = SDL_WriteIO(io, out_.data() + n, std::min<size_t>(out_.size() - n, 4096));
		n += w;
		if (w == 0) {
			if (SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) n = out_.size();
			break;
		}
	}
	// SDL_FlushIO は呼ばない。Windows では子が読み終えるまで戻らず、その間に子が大きい返事を書くと互いに待ち合う
	out_.erase(0, n);
	return out_.empty();
}

void LineProcess::read(SDL_IOStream *io, std::string &buf) {
	char b[16384];
	// 出し続ける子に付き合って戻れなくならないように、1 回に読む量を限る
	for (size_t total = 0; io && total < (4u << 20);) {
		const size_t n = SDL_ReadIO(io, b, sizeof b);
		if (n == 0) break;
		buf.append(b, n);
		total += n;
	}
}

void LineProcess::deliver(std::string &buf, bool error, bool rest) {
	// 知らせた先で close() / start() されてもよいように、先に取り出しておく
	std::vector<std::string> lines;
	size_t p = 0;
	for (size_t q; (q = buf.find('\n', p)) != std::string::npos; p = q + 1) lines.push_back(buf.substr(p, q - p));
	buf.erase(0, p);
	if (rest && !buf.empty()) {
		lines.push_back(std::move(buf));
		buf.clear();
	}
	const unsigned g = generation_;
	for (auto &l : lines) {
		if (!l.empty() && l.back() == '\r') l.pop_back();
		if (const auto &fn = error ? onErrorLine : onLine) fn(l);
		if (g != generation_) return;
	}
}

void LineProcess::poll() {
	if (!proc_) return;
	const unsigned g = generation_;
	flush();
	// 終わりを先に見る。あとに見ると、読んだあと終わるまでに書かれた行を落とす
	int code = 0;
	const bool exited = SDL_WaitProcess(proc_, false, &code);
	SDL_IOStream *const out = stream(proc_, SDL_PROP_PROCESS_STDOUT_POINTER);
	SDL_IOStream *const err = stream(proc_, SDL_PROP_PROCESS_STDERR_POINTER);
	const size_t before = in_.size() + err_.size();
	read(out, in_);
	read(err, err_);
	const bool done = exited && in_.size() + err_.size() == before;   // 読み切ってから終わりを知らせる
	deliver(err_, true, done);
	if (g != generation_) return;
	deliver(in_, false, done);
	if (g != generation_ || !done) return;
#ifdef _WIN32
	DWORD native = 0;
	if (handle_ && GetExitCodeProcess(handle_, &native)) code = static_cast<int>(native);
#endif
	release();
	if (onExit) onExit(code);
}

bool LineProcess::close(int waitMs) {
	if (!proc_) return true;
	const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(std::max(waitMs, 0));
	bool closed = false, exited = false;
	for (;;) {
		if (!closed && flush()) {
			if (SDL_IOStream *io = stream(proc_, SDL_PROP_PROCESS_STDIN_POINTER)) {
				SDL_SetPointerProperty(SDL_GetProcessProperties(proc_), SDL_PROP_PROCESS_STDIN_POINTER, nullptr);
				SDL_CloseIO(io);
			}
			closed = true;
		}
		int code = 0;
		exited = SDL_WaitProcess(proc_, false, &code);
		if (exited || SDL_GetTicks() >= until) break;
		in_.clear();
		err_.clear();
		read(stream(proc_, SDL_PROP_PROCESS_STDOUT_POINTER), in_);
		read(stream(proc_, SDL_PROP_PROCESS_STDERR_POINTER), err_);
		SDL_Delay(2);
	}
	release();
	return exited;
}

void LineProcess::release() {
#ifdef _WIN32
	if (handle_) CloseHandle(handle_);
	handle_ = nullptr;
#endif
	SDL_DestroyProcess(proc_);
	proc_ = nullptr;
	++generation_;
	out_.clear();
	in_.clear();
	err_.clear();
}

} // namespace kzpocket::sdl
