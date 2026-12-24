// 行と列のある表: 列の幅・セルの折り返し・絞り込み・行の選択・スクロールを決め、見えている所だけを UI へ渡す
//
// CSV などの、行の多い表を見るためのもの (編集はしない)。見た目は ui/table-view.tsx の TableView。
//
//   TableView table;
//   table.SetSize(w, h);   表を出す範囲 (見出しとスクロールバーを含む)
//   table.Set(std::make_shared<TableData>(MakeTable(ParseDelimited(text), true)));
//   ホイール: table.ScrollBy(dx, dy)     キー: table.HandleKey(e.key)
//   押す・動かす・離す: table.PressBar(x, y) / DragBar(x, y) / ReleaseBar()   座標は表の左上から
//   UI の命令 table (行が押された): table.SelectRow(index, shift)
//   状態: "table": table.StateJson()
//
// 文字の幅は、行が多くても速いように、測らずに見積もる (全角 1 字 = 1em)。文字列は UTF-8、長さは論理 px。
#pragma once

#include "ScrollBar.h"

#include <SDL3/SDL.h>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kzpocket::sdl {

struct TableData {
	std::vector<std::string> columns;             ///< 見出し
	std::vector<std::vector<std::string>> rows;   ///< 短い行の足りない所は空とみなす
	std::vector<bool> number;                     ///< 右に揃える列
	int linkColumn = -1;                          ///< 押して飛ぶ先の番号などの列 (無ければ -1)。空か 0 の行は、飛べない行とみなす
};

/// CSV・TSV を行と欄に分ける。" で囲んだ欄の中の区切りと改行も読む。改行は CRLF・LF・CR のどれでもよい
std::vector<std::vector<std::string>> ParseDelimited(const std::string &utf8, char separator = ',');
/// 行の並びから表を作る。header なら 1 行目を見出しに、でなければ見出しは A, B, C …。数だけの列は右に揃える
TableData MakeTable(std::vector<std::vector<std::string>> rows, bool header);

class TableView {
public:
	static constexpr float kHead = 30;            ///< 見出しの行の高さ
	static constexpr float kLine = 20, kEm = 14;  ///< 1 行の高さと、文字の大きさ (text-sm)
	static constexpr float kPadX = 8, kPadY = 5;
	static constexpr size_t kMaxLines = 40;       ///< 1 つのセルに出す行の数。余りは … にする

	/// 見ていた所。もう一度同じ表を見るときのために、アプリが覚えておける
	struct Place {
		std::string filter;
		double x = 0, y = 0;
	};

	/// data が空なら表を片付ける
	void Set(std::shared_ptr<const TableData> data, const Place &place);
	void Set(std::shared_ptr<const TableData> data) { Set(std::move(data), Place()); }
	bool Active() const { return data_ != nullptr; }
	Place CurrentPlace() const { return {filter_, scrollX_, scrollY_}; }

	/// 表を出す範囲の大きさ
	void SetSize(float w, float h);

	/// この文字を含むセルのある行だけにする (英字の大文字と小文字は区別しない)。空なら全部
	void SetFilter(const std::string &text);
	const std::string &Filter() const { return filter_; }
	size_t ShownRows() const { return order_.size(); }
	size_t TotalRows() const { return data_ ? data_->rows.size() : 0; }

	void ScrollBy(double dx, double dy);
	void ScrollPage(int pages);
	void ScrollToEdge(bool end);
	/// 上下左右・PageUp / PageDown・Space・Home / End。行を選んでいれば、上下で選ぶ行を動かす (Shift で広げる)。使ったら true
	bool HandleKey(const SDL_KeyboardEvent &k);

	/// スクロールバー (範囲は表の左上から)。押した所が帯の上なら true で、離すまで DragBar を渡す
	ScrollBar Bar(bool vertical) const;
	bool PressBar(float x, float y);
	void DragBar(float x, float y);
	void ReleaseBar() { drag_ = 0; }
	bool Dragging() const { return drag_ != 0; }

	/// 行を選ぶ。row は TableData::rows の番号。extend なら前に選んだ行からそこまで
	void SelectRow(size_t row, bool extend = false);
	void SelectAll();
	void ClearSelection() { selA_ = selB_ = kNone; }
	bool HasSelection() const { return selA_ != kNone; }
	/// 選んだ行をタブ区切りにしたもの (表計算ソフトに貼れる)
	std::string SelectedText() const;

	/// 見えている所の状態 (JSON)。表が無ければ null
	std::string StateJson() const;

	/// 文字の幅の見積もりと折り返し (試験と、同じ見た目で並べたいときのために)
	static float TextWidth(const std::string &s);
	static std::vector<std::string> Wrap(const std::string &s, float width, size_t maxLines = kMaxLines);

private:
	static constexpr size_t kNone = static_cast<size_t>(-1);

	void LayoutColumns();
	void ApplyFilter();
	void Clamp();
	void Reveal(size_t shown);
	float ViewW() const { return w_ - ScrollBar::kThick; }
	float ViewH() const;
	double ContentW() const { return lefts_.empty() ? 0.0 : lefts_.back(); }
	double ContentH() const { return tops_.empty() ? 0.0 : tops_.back(); }

	std::shared_ptr<const TableData> data_;
	std::string filter_;
	float w_ = 800, h_ = 600;
	double scrollX_ = 0, scrollY_ = 0;
	std::vector<float> natural_;    // 折り返さないときの列の幅
	std::vector<float> widths_;
	std::vector<double> lefts_;     // 列の左端。最後は全体の幅
	std::vector<bool> multiline_;   // 改行を含むセルのある列
	std::vector<unsigned char> lines_;   // 元の表の行ごとの、セルの行の数の最大
	std::vector<size_t> order_;     // 出す行 (元の表の行の番号)
	std::vector<double> tops_;      // order_ の行の上端。最後は全体の高さ
	size_t selA_ = kNone, selB_ = kNone;   // 選んだ範囲の始めと今の行 (order_ の番号)
	int drag_ = 0;                  // つかんでいるスクロールバー (1 = 縦、2 = 横)
	float grab_ = 0;                // つまみの中の、つかんだ位置
};

} // namespace kzpocket::sdl
