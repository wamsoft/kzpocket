#include "kzpocket/sdl/FontInstaller.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace kzpocket::sdl {
namespace {

fs::path u8(const std::string &s) { return fs::u8path(s); }

// ---------------------------------------------------------------------------
// SHA-256 (FIPS 180-4)
class Sha256 {
public:
	Sha256() { reset(); }
	void reset() {
		static const uint32_t init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
		std::memcpy(h_, init, sizeof(h_));
		len_ = 0;
		used_ = 0;
	}
	void update(const void *data, size_t n) {
		const auto *p = static_cast<const unsigned char *>(data);
		len_ += n;
		while (n > 0) {
			const size_t take = std::min(n, sizeof(buf_) - used_);
			std::memcpy(buf_ + used_, p, take);
			used_ += take;
			p += take;
			n -= take;
			if (used_ == sizeof(buf_)) {
				block(buf_);
				used_ = 0;
			}
		}
	}
	std::string hex() {
		const uint64_t bits = len_ * 8;
		const unsigned char pad = 0x80;
		update(&pad, 1);
		const unsigned char zero = 0;
		while (used_ != 56) update(&zero, 1);
		unsigned char lenBytes[8];
		for (int i = 0; i < 8; ++i) lenBytes[i] = static_cast<unsigned char>(bits >> (56 - 8 * i));
		update(lenBytes, 8);
		static const char *digits = "0123456789abcdef";
		std::string out;
		for (uint32_t v : h_) {
			for (int s = 28; s >= 0; s -= 4) out.push_back(digits[(v >> s) & 0xF]);
		}
		return out;
	}

private:
	static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
	void block(const unsigned char *p) {
		static const uint32_t k[64] = {
			0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
			0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
			0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
			0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
			0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
			0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
			0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
			0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
		uint32_t w[64];
		for (int i = 0; i < 16; ++i) {
			w[i] = (uint32_t(p[i * 4]) << 24) | (uint32_t(p[i * 4 + 1]) << 16) | (uint32_t(p[i * 4 + 2]) << 8) |
			       uint32_t(p[i * 4 + 3]);
		}
		for (int i = 16; i < 64; ++i) {
			const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
		for (int i = 0; i < 64; ++i) {
			const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
			const uint32_t ch = (e & f) ^ (~e & g);
			const uint32_t t1 = h + S1 + ch + k[i] + w[i];
			const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
			const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
			const uint32_t t2 = S0 + maj;
			h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
		}
		h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
	}

	uint32_t h_[8];
	unsigned char buf_[64];
	size_t used_ = 0;
	uint64_t len_ = 0;
};

// ---------------------------------------------------------------------------
// fonts.json 用の小さな JSON の読み (オブジェクト・配列・文字列・数・true/false/null)
struct JValue {
	enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
	double number = 0;
	bool boolean = false;
	std::string str;
	std::vector<JValue> items;
	std::vector<std::pair<std::string, JValue>> fields;
	const JValue *get(const char *key) const {
		for (const auto &f : fields)
			if (f.first == key) return &f.second;
		return nullptr;
	}
};

class JParser {
public:
	explicit JParser(const std::string &s) : s_(s) {}
	bool parse(JValue &out, std::string &err) {
		if (!value(out, 0)) {
			err = "JSON の形が違います (" + std::to_string(pos_) + " 文字目)";
			return false;
		}
		ws();
		if (pos_ != s_.size()) {
			err = "JSON の後ろに余分なものがあります";
			return false;
		}
		return true;
	}

private:
	void ws() {
		while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
	}
	bool lit(const char *w) {
		const size_t n = std::strlen(w);
		if (s_.compare(pos_, n, w) != 0) return false;
		pos_ += n;
		return true;
	}
	static void putUtf8(std::string &o, uint32_t cp) {
		if (cp < 0x80) o.push_back(char(cp));
		else if (cp < 0x800) { o.push_back(char(0xC0 | (cp >> 6))); o.push_back(char(0x80 | (cp & 0x3F))); }
		else if (cp < 0x10000) {
			o.push_back(char(0xE0 | (cp >> 12)));
			o.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
			o.push_back(char(0x80 | (cp & 0x3F)));
		} else {
			o.push_back(char(0xF0 | (cp >> 18)));
			o.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
			o.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
			o.push_back(char(0x80 | (cp & 0x3F)));
		}
	}
	bool hex4(uint32_t &v) {
		if (pos_ + 4 > s_.size()) return false;
		v = 0;
		for (int i = 0; i < 4; ++i) {
			const char c = s_[pos_++];
			v <<= 4;
			if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
			else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
			else return false;
		}
		return true;
	}
	bool string(std::string &o) {
		if (pos_ >= s_.size() || s_[pos_] != '"') return false;
		++pos_;
		while (pos_ < s_.size()) {
			const char c = s_[pos_++];
			if (c == '"') return true;
			if (static_cast<unsigned char>(c) < 0x20) return false;
			if (c != '\\') { o.push_back(c); continue; }
			if (pos_ >= s_.size()) return false;
			const char e = s_[pos_++];
			switch (e) {
				case '"': o.push_back('"'); break;
				case '\\': o.push_back('\\'); break;
				case '/': o.push_back('/'); break;
				case 'b': o.push_back('\b'); break;
				case 'f': o.push_back('\f'); break;
				case 'n': o.push_back('\n'); break;
				case 'r': o.push_back('\r'); break;
				case 't': o.push_back('\t'); break;
				case 'u': {
					uint32_t cp;
					if (!hex4(cp)) return false;
					if (cp >= 0xD800 && cp <= 0xDBFF && lit("\\u")) {
						uint32_t lo;
						if (!hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) return false;
						cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
					}
					putUtf8(o, cp);
					break;
				}
				default: return false;
			}
		}
		return false;
	}
	bool value(JValue &v, int depth) {
		if (depth > 32) return false;
		ws();
		if (pos_ >= s_.size()) return false;
		const char c = s_[pos_];
		if (c == '{') {
			v.kind = JValue::Object;
			++pos_;
			ws();
			if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
			for (;;) {
				ws();
				std::string key;
				if (!string(key)) return false;
				ws();
				if (pos_ >= s_.size() || s_[pos_] != ':') return false;
				++pos_;
				JValue child;
				if (!value(child, depth + 1)) return false;
				v.fields.emplace_back(std::move(key), std::move(child));
				ws();
				if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
				if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; return true; }
				return false;
			}
		}
		if (c == '[') {
			v.kind = JValue::Array;
			++pos_;
			ws();
			if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
			for (;;) {
				JValue child;
				if (!value(child, depth + 1)) return false;
				v.items.push_back(std::move(child));
				ws();
				if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
				if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; return true; }
				return false;
			}
		}
		if (c == '"') { v.kind = JValue::String; return string(v.str); }
		if (lit("true")) { v.kind = JValue::Bool; v.boolean = true; return true; }
		if (lit("false")) { v.kind = JValue::Bool; return true; }
		if (lit("null")) return true;
		const size_t start = pos_;
		while (pos_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '-' ||
		                            s_[pos_] == '+' || s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E'))
			++pos_;
		if (pos_ == start) return false;
		v.kind = JValue::Number;
		v.number = SDL_strtod(s_.substr(start, pos_ - start).c_str(), nullptr);
		return true;
	}

	const std::string &s_;
	size_t pos_ = 0;
};

/// 置き場所の中を指す相対パスか ("..", 絶対パス, ドライブ名を許さない)
bool safeRelative(const std::string &file) {
	if (file.empty() || file.find('\\') != std::string::npos || file.find(':') != std::string::npos) return false;
	if (file.front() == '/') return false;
	const fs::path p = u8(file);
	for (const fs::path &part : p) {
		const std::string s = part.u8string();
		if (s == ".." || s == "." || s.empty()) return false;
	}
	return true;
}

bool isHex64(const std::string &s) {
	if (s.size() != 64) return false;
	for (char c : s)
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
	return true;
}

std::string curlMessage(int code) {
	switch (code) {
		case 6: return "サーバーの名前を引けませんでした (ネットワークに繋がっているか確かめてください)";
		case 7: return "サーバーに繋がりませんでした";
		case 22: return "サーバーがファイルを返しませんでした (HTTP のエラー)";
		case 28: return "時間切れになりました";
		case 35: case 60: return "安全な接続 (TLS) を確かめられませんでした";
		case 37: return "ファイルを読めませんでした";
		case 1: return "使えない取得先です";
		default: return "取得に失敗しました (curl の終了コード " + std::to_string(code) + ")";
	}
}

} // namespace

// ---------------------------------------------------------------------------

std::string sha256Hex(const void *data, size_t len) {
	Sha256 h;
	h.update(data, len);
	return h.hex();
}

std::string sha256File(const std::string &path) {
	std::ifstream in(u8(path), std::ios::binary);
	if (!in) return std::string();
	Sha256 h;
	std::vector<char> buf(1 << 16);
	while (in) {
		in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
		const std::streamsize n = in.gcount();
		if (n > 0) h.update(buf.data(), static_cast<size_t>(n));
	}
	return h.hex();
}

bool parseFontManifest(const std::string &json, std::vector<FontAsset> &out, std::string &err) {
	JValue root;
	if (!JParser(json).parse(root, err)) return false;
	const JValue *files = root.kind == JValue::Object ? root.get("files") : nullptr;
	if (!files || files->kind != JValue::Array) {
		err = "files の配列がありません";
		return false;
	}
	std::vector<FontAsset> list;
	for (const JValue &f : files->items) {
		auto str = [&](const char *k) {
			const JValue *v = f.get(k);
			return v && v->kind == JValue::String ? v->str : std::string();
		};
		FontAsset a;
		a.file = str("file");
		a.url = str("url");
		a.sha256 = str("sha256");
		a.family = str("family");
		a.group = str("group");
		const JValue *size = f.get("size");
		if (size && size->kind == JValue::Number && size->number > 0) a.size = static_cast<uint64_t>(size->number);
		if (!safeRelative(a.file)) {
			err = "置き場所の外を指すファイル名です: " + a.file;
			return false;
		}
		if (a.url.empty() || !isHex64(a.sha256) || a.size == 0) {
			err = "url・sha256・size が揃っていません: " + a.file;
			return false;
		}
		list.push_back(std::move(a));
	}
	out = std::move(list);
	return true;
}

bool isAssetInstalled(const std::string &dir, const FontAsset &a) {
	const fs::path p = u8(dir) / u8(a.file);
	std::error_code ec;
	if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) != a.size || ec) return false;
	return sha256File(p.u8string()) == a.sha256;
}

std::string FontInstaller::curlPath() {
	std::vector<std::string> cand;
#ifdef _WIN32
	// PATH に置かれた別の curl を拾わないように、Windows に付いているもの (System32) を使う
	wchar_t sys[MAX_PATH] = {};
	const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
	if (n > 0 && n < MAX_PATH) cand.push_back((fs::path(std::wstring(sys, n)) / "curl.exe").u8string());
#else
	cand.push_back("/usr/bin/curl");
	cand.push_back("/bin/curl");
	cand.push_back("/usr/local/bin/curl");
	cand.push_back("/opt/homebrew/bin/curl");
#endif
	for (const std::string &c : cand) {
		std::error_code ec;
		if (fs::is_regular_file(u8(c), ec)) return c;
	}
	return std::string();
}

void FontInstaller::cancel() {
	cancel_ = true;
	std::lock_guard<std::mutex> lock(mutex_);
	if (proc_) SDL_KillProcess(proc_, true);
}

FontInstaller::Result FontInstaller::run(const std::vector<FontAsset> &assets, const std::string &dir,
                                         const ProgressFn &progress) {
	Result r;
	cancel_ = false;
	std::vector<const FontAsset *> todo;
	uint64_t total = 0;
	for (const FontAsset &a : assets) {
		if (cancel_) break;
		if (isAssetInstalled(dir, a)) {
			++r.skipped;
		} else {
			todo.push_back(&a);
			total += a.size;
		}
	}
	if (cancel_) {
		r.cancelled = true;
		r.error = "取り消しました";
		return r;
	}
	if (todo.empty()) {
		r.ok = true;
		return r;
	}
	if (curlPath().empty()) {
		r.error = "curl が見つかりません";
		return r;
	}
	uint64_t done = 0;
	for (const FontAsset *a : todo) {
		const fs::path dest = u8(dir) / u8(a->file);
		std::error_code ec;
		fs::create_directories(dest.parent_path(), ec);
		if (ec) {
			r.error = "フォルダを作れませんでした: " + dest.parent_path().u8string();
			return r;
		}
		std::string err;
		if (!fetch(*a, dest.u8string(), done, total, progress, err)) {
			r.cancelled = cancel_;
			r.error = cancel_ ? std::string("取り消しました") : a->file + ": " + err;
			return r;
		}
		done += a->size;
		++r.installed;
	}
	if (progress) progress(total, total, std::string());
	r.ok = true;
	return r;
}

bool FontInstaller::fetch(const FontAsset &a, const std::string &dest, uint64_t base, uint64_t total,
                          const ProgressFn &progress, std::string &err) {
	const std::string part = dest + ".part";
	const std::string curl = curlPath();
	// https と file (試験用) だけ。転送が 60 秒止まったら諦める
	const std::string sizeLimit = std::to_string(a.size);
	const char *args[] = {curl.c_str(),   "--fail",         "--location",       "--silent",
	                      "--proto",      "=https,file",    "--proto-redir",    "=https",
	                      "--connect-timeout", "30",        "--speed-time",     "60",
	                      "--speed-limit", "1",             "--max-filesize",   sizeLimit.c_str(),
	                      "--output",     "-",              a.url.c_str(),      nullptr};
	SDL_PropertiesID props = SDL_CreateProperties();
	SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
	SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
	SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
	SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
	SDL_Process *proc = nullptr;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (cancel_) {
			SDL_DestroyProperties(props);
			return false;
		}
		proc = SDL_CreateProcessWithProperties(props);
		proc_ = proc;
	}
	SDL_DestroyProperties(props);
	if (!proc) {
		err = std::string("curl を起動できませんでした: ") + SDL_GetError();
		return false;
	}
	auto finish = [&]() {
		std::lock_guard<std::mutex> lock(mutex_);
		proc_ = nullptr;
		SDL_DestroyProcess(proc);
	};

	std::ofstream out(u8(part), std::ios::binary | std::ios::trunc);
	if (!out) {
		SDL_KillProcess(proc, true);
		SDL_WaitProcess(proc, true, nullptr);
		finish();
		err = "書き込めませんでした: " + part;
		return false;
	}
	SDL_IOStream *io = SDL_GetProcessOutput(proc);
	Sha256 hash;
	uint64_t got = 0;
	bool tooBig = false;
	std::vector<char> buf(1 << 16);
	for (;;) {
		const size_t n = SDL_ReadIO(io, buf.data(), buf.size());
		if (n == 0) {
			if (SDL_GetIOStatus(io) == SDL_IO_STATUS_NOT_READY) {
				SDL_Delay(10);
				continue;
			}
			break;   // EOF・エラー (curl が終わった)
		}
		if (got + n > a.size) {
			tooBig = true;
			SDL_KillProcess(proc, true);
			break;
		}
		out.write(buf.data(), static_cast<std::streamsize>(n));
		hash.update(buf.data(), n);
		got += n;
		if (progress) progress(base + got, total, a.file);
		if (cancel_) break;
	}
	const bool writeOk = out.good();
	out.close();
	int code = 0;
	SDL_WaitProcess(proc, true, &code);
	finish();

	std::error_code ec;
	auto fail = [&](const std::string &msg) {
		fs::remove(u8(part), ec);
		err = msg;
		return false;
	};
	if (cancel_) return fail("取り消しました");
	if (tooBig) return fail("一覧より大きなファイルが返りました");
	if (code != 0) return fail(curlMessage(code));
	if (!writeOk) return fail("書き込めませんでした: " + part);
	if (got != a.size) return fail("大きさが一覧と合いません (" + std::to_string(got) + " / " + std::to_string(a.size) + ")");
	if (hash.hex() != a.sha256) return fail("SHA-256 が一覧と合いません (取得先が変わった可能性があります)");
	fs::rename(u8(part), u8(dest), ec);
	if (ec) {
		// Windows で使用中のファイルへは名前を変えられないので、消してからもう一度
		std::error_code ec2;
		fs::remove(u8(dest), ec2);
		fs::rename(u8(part), u8(dest), ec);
		if (ec) return fail("置けませんでした: " + dest + " (" + ec.message() + ")");
	}
	return true;
}

} // namespace kzpocket::sdl
