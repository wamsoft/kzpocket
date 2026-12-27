// TextSource の共通実装 (計測・折り返し・TEXT_RUN の配置)
#include "kzpocket/ShapedTextSource.h"
#include "kzpocket/Utf.h"

#include <pocket/runtime.h>
#include <pocket/drivers.h>
#include <pocket/spec.h>

#include <cmath>
#include <cstring>

namespace kzpocket {

namespace {

// PocketJS の焼き込みアトラスのセル高 (16px → 20) に合わせる
float DefaultLineHeight(int px) { return std::floor(px * 1.25f + 0.5f); }

bool IsWide(uint32_t cp) {
	return (cp >= 0x2e80 && cp <= 0x9fff) || (cp >= 0xac00 && cp <= 0xd7af) || (cp >= 0xf900 && cp <= 0xfaff) ||
		(cp >= 0xfe30 && cp <= 0xfe4f) || (cp >= 0xff00 && cp <= 0xffef) || (cp >= 0x20000 && cp <= 0x3ffff);
}

// 行頭禁則 (この文字の前では改行しない)
bool NoLineStart(uint32_t cp) {
	static const char16_t list[] = u"、。，．・：；？！ー）」』】〕〉》］｝〙〗ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶ々〻‐–—…‥゛゜,.):;!?]}";
	for (const char16_t *p = list; *p; p++) if (*p == cp) return true;
	return false;
}

// 行末禁則 (この文字の後では改行しない)
bool NoLineEnd(uint32_t cp) {
	static const char16_t list[] = u"（「『【〔〈《［｛〘〖([{";
	for (const char16_t *p = list; *p; p++) if (*p == cp) return true;
	return false;
}

void SplitLines(const std::string &s, std::vector<std::string> &lines) {
	size_t start = 0;
	for (;;) {
		size_t nl = s.find('\n', start);
		if (nl == std::string::npos) { lines.push_back(s.substr(start)); break; }
		lines.push_back(s.substr(start, nl - start));
		start = nl + 1;
	}
}

size_t CountCodepoints(const std::string &s) {
	size_t count = 0;
	for (size_t pos = 0; pos < s.size();) { NextCodepoint(s, pos); count++; }
	return count;
}

} // namespace

void ShapedTextSource::ClearCaches() {
	lineCache.clear();
	lineWidths.clear();
	glyphCache.clear();
}

const ShapedTextSource::ShapedLine &ShapedTextSource::Shape(const std::string &utf8line, int px) {
	std::string key = std::to_string(px) + '\x01' + utf8line;
	auto hit = lineCache.find(key);
	if (hit != lineCache.end()) return hit->second;
	if (lineCache.size() > 4096) lineCache.clear(); // 溢れたら全消し
	ShapedLine line;
	if (!ShapeLine(utf8line, px, line)) line = ShapedLine();
	return lineCache.emplace(std::move(key), std::move(line)).first->second;
}

float ShapedTextSource::LineWidth(const std::string &utf8, int px) {
	std::string key = std::to_string(px) + '\x01' + utf8;
	auto hit = lineWidths.find(key);
	if (hit != lineWidths.end()) return hit->second;
	if (lineWidths.size() > 4096) lineWidths.clear();
	ShapedLine line;
	const float width = ShapeLine(utf8, px, line) ? line.width : 0;
	lineWidths.emplace(std::move(key), width);
	return width;
}

const ShapedTextSource::CachedBitmap &ShapedTextSource::GetGlyph(int face, uint32_t gid, int px, bool bold, uint64_t &key) {
	key = ((uint64_t)(face & 0xff) << 56) | ((uint64_t)(bold ? 1 : 0) << 55) | ((uint64_t)(px & 0x7fff) << 40) | gid;
	auto hit = glyphCache.find(key);
	if (hit != glyphCache.end()) return hit->second;
	CachedBitmap &c = glyphCache[key];
	c.valid = RenderGlyph(face, gid, px, bold, c.bmp);
	if (!c.valid) c.bmp = GlyphBitmap();
	return c;
}

void ShapedTextSource::Measure(const std::string &utf8, uint32_t slot, float tracking, float lineHeight, float &w, float &h) {
	int px; bool bold;
	SlotStyle(slot, px, bold);
	std::vector<std::string> lines;
	SplitLines(utf8, lines);
	float lh = std::isnan(lineHeight) ? DefaultLineHeight(px) : lineHeight;
	w = 0;
	for (const auto &line : lines) {
		const ShapedLine &shaped = Shape(line, px);
		float lw = shaped.width + tracking * (float)CountCodepoints(line);
		if (lw > w) w = lw;
	}
	h = lh * (float)lines.size();
}

void ShapedTextSource::Wrap(const std::string &utf8, uint32_t slot, float maxWidth, std::vector<uint32_t> &breaks) {
	int px; bool bold;
	SlotStyle(slot, px, bold);
	breaks.clear();
	std::vector<std::string> lines;
	SplitLines(utf8, lines);
	uint32_t utf16Base = 0; // 行頭の UTF-16 位置
	for (size_t li = 0; li < lines.size(); li++) {
		const std::string &line = lines[li];
		// コードポイントごとの UTF-8 開始位置・UTF-16 位置・送り幅
		std::vector<uint32_t> cps, u16;
		std::vector<size_t> bytePos;
		uint32_t u = utf16Base;
		for (size_t pos = 0; pos < line.size();) {
			bytePos.push_back(pos);
			uint32_t cp = NextCodepoint(line, pos);
			cps.push_back(cp); u16.push_back(u);
			u += cp >= 0x10000 ? 2 : 1;
		}
		std::vector<float> adv(cps.size(), 0.0f);
		const ShapedLine &shaped = Shape(line, px);
		for (const auto &g : shaped.glyphs) {
			// cluster は行の UTF-8 バイト位置。その位置を含むコードポイントに送り幅を足す
			size_t lo = 0, hi = bytePos.size();
			while (hi - lo > 1) { size_t mid = (lo + hi) / 2; if (bytePos[mid] <= g.cluster) lo = mid; else hi = mid; }
			if (!adv.empty()) adv[lo] += g.advance;
		}
		size_t lineStart = 0;
		long lastOpp = -1;
		float x = 0;
		for (size_t i = 0; i < cps.size(); i++) {
			if (i > lineStart) {
				uint32_t prev = cps[i - 1], cur = cps[i];
				bool opp = prev == ' ' || ((IsWide(prev) || IsWide(cur)) && cur != ' ');
				if (opp && !NoLineStart(cur) && !NoLineEnd(prev)) lastOpp = (long)i;
			}
			x += adv[i];
			if (x > maxWidth && i > lineStart && cps[i] != ' ') {
				size_t brk = lastOpp > (long)lineStart ? (size_t)lastOpp : i;
				breaks.push_back(u16[brk]);
				lineStart = brk;
				lastOpp = -1;
				x = 0;
				for (size_t k = brk; k <= i; k++) x += adv[k];
			}
		}
		utf16Base = u + 1; // 改行 '\n' の分
	}
}

bool ShapedTextSource::LayoutGlyphs(const pocket_draw_op *op, float scale, std::vector<Glyph> &out, uint32_t &color) {
	out.clear();
	const uint32_t *w = op->words;
	uint32_t code = w[0];
	size_t header = code == POCKET_DRAW_OP_TEXT_RUN_XF ? 12 : 8;
	if (op->word_count < header) return false;
	uint32_t slot = w[1] & 0xff;
	uint32_t align = (w[1] >> 8) & 0xff;
	float tracking = (float)(int16_t)(w[1] >> 16) / 256.0f;
	float f[4];
	memcpy(f, &w[2], sizeof(f));
	float originX = f[0], originY = f[1], boxW = f[2], lineHeight = f[3];
	color = w[6];
	uint32_t byteLen = w[7];
	if (op->word_count < header + (byteLen + 3) / 4) return false;
	std::string text((const char *)&w[header], byteLen);

	// 溢れたら全消し (out が指す画像を壊さないよう、配置を始める前にだけ消す)
	if (glyphCache.size() > 8192) glyphCache.clear();

	int px; bool bold;
	SlotStyle(slot, px, bold);
	int ppx = (int)std::floor(px * scale + 0.5f);
	float lh = (std::isnan(lineHeight) ? DefaultLineHeight(px) : lineHeight) * scale;

	std::vector<std::string> lines;
	SplitLines(text, lines);
	for (size_t li = 0; li < lines.size(); li++) {
		const ShapedLine &shaped = Shape(lines[li], ppx);
		float lineW = shaped.width + tracking * scale * (float)CountCodepoints(lines[li]);
		float x0 = originX * scale;
		if (align == 1) x0 += (boxW * scale - lineW) * 0.5f;
		else if (align == 2) x0 += boxW * scale - lineW;
		float top = originY * scale + lh * (float)li;
		float baseline = top + (lh - (shaped.ascent + shaped.descent)) * 0.5f + shaped.ascent;
		size_t gi = 0;
		for (const auto &g : shaped.glyphs) {
			uint64_t key;
			const CachedBitmap &c = GetGlyph(g.face, g.gid, ppx, bold, key);
			if (c.valid && c.bmp.width > 0 && c.bmp.height > 0) {
				int gx = (int)std::floor(x0 + g.x + tracking * scale * (float)gi + 0.5f) + c.bmp.left;
				int gy = (int)std::floor(baseline - g.y + 0.5f) - c.bmp.top;
				out.push_back(Glyph{ key, gx, gy, c.bmp.width, c.bmp.height, c.bmp.pixels.data(), c.bmp.color });
			}
			gi++;
		}
	}
	return true;
}

} // namespace kzpocket
