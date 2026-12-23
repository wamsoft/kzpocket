// UI へ送る状態の JSON を組み立てる小物 (kzpocket_sdl の中だけで使う)
#pragma once

#include <cmath>
#include <cstdio>
#include <string>

namespace kzpocket::sdl {

inline std::string quote(const std::string &s) {
	std::string out = "\"";
	for (const char ch : s) {
		const unsigned char c = static_cast<unsigned char>(ch);
		if (c == '"' || c == '\\') { out += '\\'; out += ch; }
		else if (c < 0x20) {
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\u%04x", c);
			out += buf;
		} else out += ch;
	}
	return out + "\"";
}

inline std::string number(float v) {
	// ロケールで小数点が変わらないように、1/100 の整数から組み立てる
	const long long n = std::llround(static_cast<double>(v) * 100.0);
	const long long a = n < 0 ? -n : n;
	std::string frac = std::to_string(a % 100);
	if (frac.size() < 2) frac = "0" + frac;
	return (n < 0 ? "-" : "") + std::to_string(a / 100) + "." + frac;
}

} // namespace kzpocket::sdl
