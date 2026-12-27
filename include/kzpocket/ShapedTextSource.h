// TextSource の共通実装: 計測・折り返し (禁則)・TEXT_RUN の配置を kzpocket で持ち、
// エンジンには「1 行のシェイピング」と「グリフ画像」だけを求める
//
// エンジンをまたいで同じ規則で並ぶ (エンジンが違っても折り返し位置・文字位置がそろう)。
// 規則: 行の高さの既定は px * 1.25 (PocketJS の焼き込みアトラスのセル高に合わせる)、
// 和文・空白で折り返し、簡単な行頭/行末禁則、ベースラインは行の高さの中で ascent + descent を中央に置く。
#pragma once

#include "TextSource.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace kzpocket {

class ShapedTextSource : public TextSource {
public:
	void Measure(const std::string &utf8, uint32_t slot, float tracking, float lineHeight, float &w, float &h) override;
	void Wrap(const std::string &utf8, uint32_t slot, float maxWidth, std::vector<uint32_t> &breaks) override;
	bool LayoutGlyphs(const pocket_draw_op *op, float scale, std::vector<Glyph> &out, uint32_t &color) override;

	virtual ~ShapedTextSource() = default;

	// 1 行 (改行を含まない UTF-8) を px の大きさで並べたときの幅。並べられなければ 0
	float LineWidth(const std::string &utf8, int px);

	// キャッシュを捨てる (フォントを替えたときなど)
	void ClearCaches();

protected:
	// シェイピング済みのグリフ。x, y はペン位置 (ベースライン原点) + オフセット、y は上向きが正
	struct ShapedGlyph { uint32_t gid; int face; float x, y, advance; uint32_t cluster; };
	struct ShapedLine { std::vector<ShapedGlyph> glyphs; float width = 0, ascent = 0, descent = 0; };
	// グリフ画像 (color = false: 1 byte/px のカバレッジ、true: α 掛け済み B,G,R,A)。left / top はベースライン原点からの位置
	struct GlyphBitmap { bool color = false; int left = 0, top = 0, width = 0, height = 0; std::vector<uint8_t> pixels; };

	// 1 行 (改行を含まない UTF-8) を px の大きさでシェイピングする。フォールバックはエンジン側で解決し、
	// face はエンジンが決める番号 (RenderGlyph に渡る)。cluster は行の UTF-8 のバイト位置。
	// utf8 が空でも ascent / descent (第 1 フォントの値) は埋める
	virtual bool ShapeLine(const std::string &utf8, int px, ShapedLine &out) = 0;
	// グリフ画像を作る (bold は擬似太字)
	virtual bool RenderGlyph(int face, uint32_t gid, int px, bool bold, GlyphBitmap &out) = 0;

private:
	std::unordered_map<std::string, ShapedLine> lineCache;   // キー = px + 行の UTF-8 (毎フレーム描き直すので必須)
	std::unordered_map<std::string, float> lineWidths;       // LineWidth の分。1 字ずつ縮めて測る使い方で lineCache を溢れさせない
	struct CachedBitmap { GlyphBitmap bmp; bool valid = false; };
	std::unordered_map<uint64_t, CachedBitmap> glyphCache;   // キー = face, gid, px, bold

	const ShapedLine &Shape(const std::string &utf8line, int px);
	const CachedBitmap &GetGlyph(int face, uint32_t gid, int px, bool bold, uint64_t &key);
};

} // namespace kzpocket
