// UTF-8 / UTF-16 の変換 (プラットフォーム API に頼らない)
#pragma once

#include <cstdint>
#include <string>

namespace kzpocket {

// UTF-8 を 1 コードポイント読む。pos は次の位置へ進む
inline uint32_t NextCodepoint(const std::string &s, size_t &pos) {
	unsigned char c = (unsigned char)s[pos];
	uint32_t cp; int extra;
	if (c < 0x80) { cp = c; extra = 0; }
	else if ((c >> 5) == 6) { cp = c & 0x1f; extra = 1; }
	else if ((c >> 4) == 14) { cp = c & 0x0f; extra = 2; }
	else { cp = c & 0x07; extra = 3; }
	pos++;
	for (int k = 0; k < extra && pos < s.size(); k++, pos++) cp = (cp << 6) | ((unsigned char)s[pos] & 0x3f);
	return cp;
}

inline std::u16string Utf8ToUtf16(const std::string &s) {
	std::u16string out;
	size_t i = 0;
	while (i < s.size()) {
		uint32_t cp = NextCodepoint(s, i);
		if (cp >= 0x10000) {
			cp -= 0x10000;
			out.push_back((char16_t)(0xd800 + (cp >> 10)));
			out.push_back((char16_t)(0xdc00 + (cp & 0x3ff)));
		} else out.push_back((char16_t)cp);
	}
	return out;
}

// 0 終端の UTF-16
inline std::string Utf16ToUtf8(const char16_t *p) {
	std::string out;
	while (*p) {
		uint32_t cp = (uint32_t)*p++;
		if (cp >= 0xd800 && cp < 0xdc00 && *p >= 0xdc00 && *p < 0xe000) cp = 0x10000 + ((cp - 0xd800) << 10) + ((uint32_t)*p++ - 0xdc00);
		if (cp < 0x80) out += (char)cp;
		else if (cp < 0x800) { out += (char)(0xc0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3f)); }
		else if (cp < 0x10000) { out += (char)(0xe0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3f)); out += (char)(0x80 | (cp & 0x3f)); }
		else { out += (char)(0xf0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3f)); out += (char)(0x80 | ((cp >> 6) & 0x3f)); out += (char)(0x80 | (cp & 0x3f)); }
	}
	return out;
}

} // namespace kzpocket
