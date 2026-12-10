// glyphware (FreeType + HarfBuzz のフォントエンジン) で文字を扱う TextSource
//
// glyphware を直接リンクできるエンジン (jsengine など) 向け。吉里吉里Z は本体のフォント機構 (中身は同じ glyphware)
// を通す PocketText を使う。どちらも ShapedTextSource の規則で並ぶので、同じフォントなら結果がそろう。
// CMake で glyphware のターゲットがあるときだけ kzpocket_glyphware として作る
#pragma once

#include "ShapedTextSource.h"
#include <memory>
#include <vector>

namespace glyphware { class Face; }

namespace kzpocket {

class GlyphwareTextSource : public ShapedTextSource {
public:
	// chain はフォールバックの順 (先頭が主フォント。行の高さはそれで決まる)
	explicit GlyphwareTextSource(std::vector<std::shared_ptr<glyphware::Face>> chain);
	~GlyphwareTextSource();

	// フォントのバイト列から Face を開く (index は TTC の番号)。開けなければ nullptr
	static std::shared_ptr<glyphware::Face> OpenFace(std::vector<uint8_t> bytes, const std::string &key, int index = 0);

	size_t FaceCount() const { return chain.size(); }

protected:
	bool ShapeLine(const std::string &utf8, int px, ShapedLine &out) override;
	bool RenderGlyph(int face, uint32_t gid, int px, bool bold, GlyphBitmap &out) override;

private:
	std::vector<std::shared_ptr<glyphware::Face>> chain;
};

} // namespace kzpocket
