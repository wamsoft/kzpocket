//---------------------------------------------------------------------------
//!@file 定義から組み立てる入力画面
//
// 定義は、部品の種類 (type) と属性を並べた辞書 (Value)。知らない部品名は DialogError にする。
// 描画も窓も知らないので、画面の中身 (OverlayLogic) としてだけ働く。閉じるまで待つことはしない。
// 呼ぶ側は 1 フレームごとに 入力を渡す → FlushActions → Idle → Screen::Update の順で呼ぶ。
// 設計: docs/ダイアログの使い方.md
//---------------------------------------------------------------------------
#pragma once

#include "Overlay.h"
#include "Parts.h"
#include "Value.h"

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <vector>

namespace kzpocket { namespace dialog {

//! @brief 定義や引数の誤り
class DialogError : public std::runtime_error { using std::runtime_error::runtime_error; };

class Dialog;

//! @brief 呼ぶ側が用意するもの (どれも省ける)。すべて Dialog を呼んだスレッドで呼ぶ。
//!        この中で Dialog を破棄してはいけない (閉じるのは Close。破棄は FlushActions などから戻ったあと)
struct DialogHost {
	//! 部品の操作を伝える (id, 値)。ボタンは None。FlushActions の中で呼ぶ
	std::function<void(const std::string& id, const Value& value)> action;
	//! 一覧の行の絵を作る (id, 番号, 幅, 高さ → 幅 * 高さ の濃さ)。偽なら選択肢の文字をそのまま出す。Idle の中で呼ぶ
	std::function<bool(const std::string& id, int index, int width, int height, std::vector<uint8_t>& alpha)> drawItem;
	//! slider の値を value_var の変数へ入れるときの文字。省くと Value::Text (0 は "+0.0")
	std::function<std::string(double value)> realText;
	//! 経過時間 (ms)。省くと std::chrono::steady_clock
	std::function<uint32_t()> clock;
	//! 画面のキーボードなど、子の画面を上に重ねる。閉じたら closed を 1 回呼ぶ (出せなかったら偽を渡す)。
	//! 閉じるまで待ってから戻っても、すぐに戻って後で closed を呼んでもよい。省くとキーボードは出ない
	std::function<void(std::shared_ptr<Dialog> child, std::function<void(bool shown)> closed)> open;
};

class Dialog : public OverlayLogic {
public:
	//! @brief 定義が正しくなければ DialogError を投げる
	Dialog(const Value& definition, DialogHost host);
	~Dialog();
	Dialog(const Dialog&) = delete;
	Dialog& operator=(const Dialog&) = delete;

	void SetVar(const std::string& name, const std::string& value);
	std::string GetVar(const std::string& name) const;
	//! @brief 選択肢を差し替える (選んでいる行は SetSelected で)。id の部品が無ければ false
	bool SetOptions(const std::string& id, std::vector<std::string> options);
	//! @brief 選んでいる番号。通知は出さない
	bool SetSelected(const std::string& id, const std::vector<int>& indexes);
	Value GetSelected(const std::string& id) const;
	//! @brief image に出す絵 (0xaarrggbb)。空なら消す
	bool SetImage(const std::string& id, int width, int height, std::vector<uint32_t> pixels);
	bool SetFocus(const std::string& id);
	//! @brief 上に出している画面のキーボードも取り消す
	void Close(const std::string& action);
	const std::string& Action() const { return action_; }
	//! @brief id → 値 / 選択肢を持つ部品の id → 番号
	void GetValues(std::map<std::string, Value>& values, std::map<std::string, int>& indexes) const;

	std::string Title() const override { return title_; }
	void Layout(int width, int height, float scale, bool dark, TextMeasure& text, Frame& out) override;
	void OnKey(Key key) override;
	void OnPointer(int x, int y, bool down) override;
	void OnScroll(int x, int y, int dy) override;
	void OnText(const std::string& utf8) override;
	void OnCloseRequest() override { Close(std::string()); }
	bool WantsText() const override;
	bool Done() const override { return done_; }

	const std::vector<Area>& OpaqueRects() const override { return opaque_; }
	const std::vector<Mask>& Masks() const override { return masks_; }
	void Idle() override;
	bool Dark() const override { return dark_; }
	bool Dim() const override { return dim_; }
	bool Caret(Area& area, int& cursor) const override;
	void OnDelete() override;
	void SetModifiers(bool extend, bool toggle) override { extend_ = extend; toggle_ = toggle; }
	void SelectAll() override;
	std::string TakeSelection(bool cut) override;
	void FlushActions() override;
	bool OnPad(PadButton button) override;
	void OpenKeyboard() override;
	bool A11yTree(a11y::snapshot& out) override;
	void A11yPerform(a11y::node_id id, a11y::action act, const a11y::action_arg& arg) override;

private:
	struct Node;
	struct Draw;
	std::unique_ptr<Node> Parse(const Value& v);
	void Collect(Node& n);
	int NaturalWidth(const Node& n, const Painter& p) const;
	int HeightFor(const Node& n, int width, const Painter& p) const;
	void Place(Node& n, int x, int y, int w, int h, const Painter& p);
	void Paint(Node& n, Draw& d);
	void PaintText(Node& n, Draw& d, bool focus);
	void PaintPopup(Draw& d);
	std::string TextOf(const Node& n) const;
	void Focus(int index, bool reveal);
	bool MoveFocus(int dx, int dy);
	void Recollect();
	bool PressPrimary();
	void ScrollText(int pages, int rows);
	Node* BarAt(Node& n, int x, int y) const;
	void DragBar(int y);
	const std::vector<std::string>& WrappedLines(const Node& n, int width, const Painter& p) const;
	void Step(Node& n, int dir);
	void Activate(Node& n);
	void Select(Node& n, int index);
	enum class Pick { Only, Toggle, Range };
	void Choose(Node& n, int index, Pick how);
	void MoveRow(Node& n, int index);
	void TurnOn(Node& n);
	Node* Find(const std::string& id) const;
	void PaintImage(Node& n, Draw& d);
	void SetSlider(Node& n, double value);
	std::string VarText(const Node& n) const;   // value_var に入れる文字
	void Notify(Node& n);
	uint32_t Now() const;
	void CloseChild();
	Value ValueOf(const Node& n) const;
	Node* Focused() const;
	Node* At(int x, int y) const;
	void ScrollInto(Node& n);
	void CaretAt(Node& n, int x, int y, bool extend);
	void Insert(Node& n, const std::string& utf8);
	void EraseBefore(Node& n);
	struct Speech;
	std::string SpokenName(const Node& n) const;
	void Speak(Node& n, Speech& s, std::vector<a11y::node_id>& siblings);
	void SpeakText(Node& n, a11y::node& out);

	std::string title_;
	int width_ = 0, height_ = 0;          // "size" (100% での上限。0 = 決めない)
	bool dark_ = false, dim_ = true;
	int halign_ = 0, valign_ = 0, surfaceH_ = 0;   // -1 = 左 / 上、0 = 中央、1 = 右 / 下
	std::unique_ptr<Node> root_;
	std::vector<Node*> order_;            // 焦点を置ける部品 (並び順)
	int focus_ = -1;
	bool showFocus_ = false;
	bool extend_ = false;                 // 次のカーソル移動で範囲を選ぶ (Shift)
	bool toggle_ = false;                 // 次に押した行を、選んだものに足す (Ctrl)
	Node* popup_ = nullptr;               // 選択肢を開いている部品
	int popupAt_ = 0;
	Area popupRect_, panel_;
	int popupRow_ = 1;
	Scroll popupScroll_;
	Node* press_ = nullptr;
	Node* bar_ = nullptr;                 // 送りの印をつかんでいる部品
	int barWidth_ = 0, barGap_ = 0;
	Node* clicked_ = nullptr;             // 続けて 2 回押したかを見る
	int clickedAt_ = -1;
	uint32_t clickedTick_ = 0;
	std::vector<Mask> masks_;
	std::vector<std::pair<Node*, int>> wanted_;   // 見えているのに、まだ絵の無い行
	int maskSerial_ = 0;
	int px_ = -1, py_ = -1;
	bool down_ = false, pressPopup_ = false;
	TextMeasure* measure_ = nullptr;   // 表示中だけ有効 (Screen のもの)
	std::vector<Area> opaque_;
	std::map<std::string, std::string> vars_;
	std::vector<std::pair<std::string, Value>> pending_;
	DialogHost host_;
	std::shared_ptr<int> alive_;          // 自分があるか (子が閉じたときに見る)
	std::weak_ptr<Dialog> child_;         // 上に出している画面のキーボード
	std::function<void(const std::string&)> keyboard_;   // 自分が画面のキーボードのとき、キーの処理
	bool done_ = false;
	std::string action_;
	int serial_ = 0, nodes_ = 0;          // 読み上げ用の番号 (画面ごと / 部品ごと)
};

} } // namespace kzpocket::dialog
