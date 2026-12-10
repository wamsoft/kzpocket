// glyphware で文字を扱う TextSource
#include "kzpocket/GlyphwareTextSource.h"

#include <glyphware/Blob.h>
#include <glyphware/Face.h>
#include <glyphware/Layout.h>

#include <cstring>

namespace kzpocket {

GlyphwareTextSource::GlyphwareTextSource(std::vector<std::shared_ptr<glyphware::Face>> c) {
	for (auto &f : c) if (f) chain.push_back(std::move(f));
}

GlyphwareTextSource::~GlyphwareTextSource() = default;

std::shared_ptr<glyphware::Face> GlyphwareTextSource::OpenFace(std::vector<uint8_t> bytes, const std::string &key, int index) {
	if (bytes.empty()) return nullptr;
	auto blob = std::make_shared<glyphware::OwnedFontBlob>(bytes.data(), bytes.size());
	return glyphware::Face::open(blob, key, index);
}

bool GlyphwareTextSource::ShapeLine(const std::string &utf8, int px, ShapedLine &out) {
	out = ShapedLine();
	if (chain.empty() || px <= 0) return false;
	if (utf8.empty()) {
		if (!chain[0]->setPixelSize(px)) return false;
		glyphware::LineMetrics m = chain[0]->lineMetrics();
		out.ascent = m.ascent; out.descent = m.descent;
		return true;
	}
	// 吉里吉里Z の TVPFontShapeLine (BASEDIR_AUTO) と同じ呼び方
	glyphware::LineLayout layout = glyphware::layoutLine(utf8, glyphware::BaseDirection::Auto, chain, px);
	out.width = layout.width; out.ascent = layout.ascent; out.descent = layout.descent;
	out.glyphs.reserve(layout.glyphs.size());
	for (const auto &g : layout.glyphs) {
		int face = -1;
		for (size_t i = 0; i < chain.size(); i++) if (chain[i].get() == g.face) { face = (int)i; break; }
		out.glyphs.push_back(ShapedGlyph{ g.gid, face, g.x + g.xOffset, g.y + g.yOffset, g.advance, g.cluster });
	}
	return true;
}

bool GlyphwareTextSource::RenderGlyph(int face, uint32_t gid, int px, bool bold, GlyphBitmap &out) {
	if (face < 0 || face >= (int)chain.size()) return false;
	glyphware::Face &f = *chain[face];
	if (!f.setPixelSize(px)) return false;
	glyphware::GlyphBitmap bmp;
	if (!f.glyphBitmap(gid, true, bmp, bold, false)) return false;
	// Mono は glyphware 側で 8bit グレーに直してある
	out.color = bmp.format == glyphware::BitmapFormat::BGRA;
	int bpp = out.color ? 4 : 1;
	out.left = bmp.left; out.top = bmp.top; out.width = bmp.width; out.height = bmp.rows;
	out.pixels.resize((size_t)bmp.width * bmp.rows * bpp);
	for (int r = 0; r < bmp.rows; r++) {
		const uint8_t *src = bmp.pitch >= 0 ? bmp.buffer + (size_t)r * bmp.pitch
			: bmp.buffer + (size_t)(bmp.rows - 1 - r) * (size_t)(-bmp.pitch);
		memcpy(out.pixels.data() + (size_t)r * bmp.width * bpp, src, (size_t)bmp.width * bpp);
	}
	return true;
}

} // namespace kzpocket
