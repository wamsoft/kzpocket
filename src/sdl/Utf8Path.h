#pragma once
// UTF-8 の文字列と std::filesystem::path の行き来。C++20 では u8string() が std::u8string を返し、u8path が非推奨になる

#include <filesystem>
#include <string>

namespace kzpocket::sdl {

inline std::string utf8(const std::filesystem::path &p) {
	const auto s = p.u8string();
	return std::string(s.begin(), s.end());
}

inline std::filesystem::path pathOf(const std::string &s) {
#if defined(__cpp_char8_t)
	return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
	return std::filesystem::u8path(s);
#endif
}

} // namespace kzpocket::sdl
