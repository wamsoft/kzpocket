// PocketJS の文字をエンジンのフォント機構で扱う口
//
// kzpocket は文字だけはエンジンに頼る (シェイピング・フォールバック・ラスタライズはエンジンごとに違うため)。
// エンジンごとにこれを実装して PocketView / PocketGpu に渡す (吉里吉里Z は glyphware、jsengine は ThorVG など)。
// どの関数も PocketJS の Rust コアから (間接に) 呼ばれる。例外を投げてもよい (呼ぶ側が受け止めて失敗扱いにする)
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct pocket_draw_op;

namespace kzpocket {

class TextSource {
public:
	// ---- レイアウト (core のレイアウト計算から呼ばれる。単位は論理 px)
	// 文字列 (改行を含みうる) のいちばん広い行の幅と全体の高さ。lineHeight が NaN ならスロットの既定値
	virtual void Measure(const std::string &utf8, uint32_t slot, float tracking, float lineHeight, float &w, float &h) = 0;
	// 折り返し位置 (UTF-16 単位、昇順)
	virtual void Wrap(const std::string &utf8, uint32_t slot, float maxWidth, std::vector<uint32_t> &breaks) = 0;

	// ---- 描画 (TEXT_RUN / TEXT_RUN_XF。CPU 版・GPU 版で共通)
	// 配置済みのグリフ 1 つ。x, y は画像の左上 (物理 px)
	struct Glyph {
		uint64_t key;            // 同じ画像なら同じ値 (GPU 版のアトラスのキー。フォント・グリフ・大きさ・太さを含める)
		int x, y;
		int width, height;
		const uint8_t *pixels;   // color = false: 1 byte/px のカバレッジ、true: B,G,R,A (α 掛け済み)。次の LayoutGlyphs まで有効
		bool color;              // カラー絵文字
	};
	// op を scale 倍の物理 px でグリフの並びにする (TEXT_RUN_XF の変形は呼ぶ側が掛ける)。
	// color は文字色 (ABGR)。命令が壊れていれば false
	virtual bool LayoutGlyphs(const pocket_draw_op *op, float scale, std::vector<Glyph> &out, uint32_t &color) = 0;

protected:
	~TextSource() = default;
};

// PocketJS (spec.ts) のフォントスロット → ピクセルサイズ・太字。0..6 = 12/14/16/18/20/24/36px、7..13 = その太字、
// 14/15 = 54px の通常/太字、16..18 = 等幅 12/14/16px、19/20 = 10px の通常/太字。それ以外 (アプリ定義) は 16px
void SlotStyle(uint32_t slot, int &px, bool &bold);

} // namespace kzpocket
