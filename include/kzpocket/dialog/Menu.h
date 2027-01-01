//---------------------------------------------------------------------------
//!@file メニューのバーと一覧 (Windows の標準メニューの寸法・色・動きに合わせたもの)
//
// 項目の木 (MenuNode) を渡すと、配置・選択・開閉・画像の合成までを受け持つ。窓・イベント・時刻・スクリプトは
// 知らない。座標はすべて描画面の物理 px、文字は UTF-8。使い方: docs/メニューの使い方.md
//---------------------------------------------------------------------------
#pragma once

#include "A11y.h"
#include "Overlay.h"
#include "Screen.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kzpocket { namespace dialog {

//---------------------------------------------------------------------------
//! @brief メニューの項目。木は呼ぶ側が持ち、中身を変えたら Menu::Touch、木から外す前に Menu::Leaving を呼ぶ
struct MenuNode {
	std::string caption;    //!< & の次の字が選ぶためのキー、&& は & そのもの、\t の後ろは右側の文字、"-" は区切り線
	std::string shortcut;   //!< 右側に出すショートカットの名前 (あれば caption の \t より優先)
	int key = 0;            //!< ショートカットのキー (0 = 無し)。番号の意味は呼ぶ側が決める
	int mods = 0;           //!< 同、MenuKeys::Shift / Alt / Ctrl / Super
	bool checked = false, radio = false, enabled = true, visible = true;
	int group = -1;         //!< 同じ親・同じ番号の radio を 1 組と見る (印の付け替えは CheckMenuNode)
	int id = 0;             //!< 1 からの、木の中で重ならない番号 (読み上げの部品の番号になる)
	MenuNode* parent = nullptr;
	std::vector<MenuNode*> children;
	void* owner = nullptr;  //!< 呼ぶ側が自由に使う

	bool Separator() const { return caption == "-"; }
	bool HasMenu() const { return !children.empty(); }
	bool Within(const MenuNode* top) const
	{
		for (const MenuNode* n = this; n; n = n->parent) if (n == top) return true;
		return false;
	}
	//! @brief 自分と親がどれも選べる状態か (ショートカットで選ばれたときに見る)
	bool Reachable() const
	{
		for (const MenuNode* n = this; n; n = n->parent) if (!n->enabled) return false;
		return true;
	}
};

//! @brief 印を付ける・外す。radio なら同じ組のほかの印を外す
void CheckMenuNode(MenuNode& node, bool checked);
//! @brief ショートカットが同じ項目。無ければ null (選べない項目も返す)
MenuNode* FindMenuShortcut(MenuNode& top, int key, int mods);

//! @brief メニューに出す名前。& と、選ぶためのキーを示す末尾の「(S)」は外す。right には右側に出す文字
std::string MenuCaption(const MenuNode& node, std::string* right);

//---------------------------------------------------------------------------
class Menu : public ScreenLogic {
public:
	enum Align { AlignCenter = 4, AlignRight = 8, AlignMiddle = 0x10, AlignBottom = 0x20 };   //!< Popup の align。無指定 = 左・上

	//! @brief 選ばれたとき (一覧を閉じた後) に呼ばれる
	std::function<void(MenuNode&)> onChoose;

	void SetRoot(MenuNode* root) { Close(); root_ = root; Touch(); }
	MenuNode* Root() const { return root_; }

	bool BarShown() const { return root_ && !root_->children.empty() && ((root_->visible && !elsewhere_) || temporary_); }
	void BarElsewhere(bool b) { elsewhere_ = b; }              //!< バーは OS のメニューに出す。ここでは一時的に呼び出すものだけ
	bool Active() const { return bar_ || !path_.empty(); }     //!< 選んでいる最中 (入力を全部受け取る)
	bool Shown() const { return BarShown() || !path_.empty(); }
	bool PopupOnly() const { return popup_; }
	bool Animating() const { return temporary_ && slide_ < 1; }

	void Touch() { version_++; }
	unsigned Version() const { return version_; }
	void Leaving(const MenuNode& node);

	// ---- 開く・閉じる
	void Popup(MenuNode& node, int x, int y, unsigned align);
	void EnterBar(bool temporary);           //!< バーで選び始める
	bool OpenMnemonic(const std::string& ch); //!< バーの項目を & のキーで開く
	void Close();

	// ---- バーの高さだけを先に知る (窓の上端に場所を取るため)
	bool KnowsBar(float scale) const;        //!< 今の項目の文字の幅を、もう測ってあるか
	void MeasureOnly(bool b) { measureOnly_ = b; }   //!< 次の Layout は測るだけで、何も描かない
	int BarHeight(int width, float scale) const;     //!< 出しっぱなしのバーの高さ (KnowsBar のとき)。無ければ 0
	void SetBarUnit(int px) { if (barUnit_ != px) { barUnit_ = px; Touch(); } }   //!< バーの高さをこの倍数に切り上げる

	// ---- 入力。true = 受け取った
	void Tick(uint64_t now);
	bool Move(int x, int y);
	bool Press(int x, int y);
	void Release(int x, int y);
	void Leave();
	void Wheel(int dy);
	void Letter(const std::string& ch);
	void OnKey(Key key) override;

	// ---- 読み上げ。位置は、いちばん新しい Layout のもの
	bool A11yTree(a11y::snapshot& out) const;
	void A11yPerform(a11y::node_id id, a11y::action act);

	// ---- 描画
	struct Stroke {   //!< 角の丸い線。点が 1 つなら丸
		std::vector<std::pair<float, float>> points;
		float width = 1;
		uint32_t color = 0;
		Area clip;
		bool operator==(const Stroke& o) const { return points == o.points && width == o.width && color == o.color && clip == o.clip; }
	};
	struct Look {
		Area bar;                      //!< 大きさ 0 なら無し
		std::vector<Area> popups;      //!< 奥から順
		std::vector<Stroke> strokes;
		int radius = 0; float scale = 1;
		bool operator==(const Look& o) const { return bar == o.bar && popups == o.popups && strokes == o.strokes && radius == o.radius && scale == o.scale; }
	};
	const Look& Shape() const { return look_; }
	Area Bounds(int width, int height) const;                //!< 影まで含めた範囲
	//! @brief Bounds の大きさの画素 (アルファを掛けた値) を書く
	void Compose(const Screen& screen, const Area& bounds, uint32_t* to, Composer::Format format = Composer::Format::Argb) const;

	// ---- ScreenLogic
	std::string Title() const override { return "menu"; }
	void Layout(int width, int height, float scale, bool dark, TextMeasure& text, Frame& out) override;
	void OnPointer(int, int, bool) override {}
	void OnScroll(int, int, int) override {}
	void OnText(const std::string&) override {}
	void OnCloseRequest() override { Close(); }
	bool WantsText() const override { return false; }
	bool Done() const override { return false; }

private:
	struct Row { int index = 0, y = 0, h = 0; };
	struct Level {
		MenuNode* node = nullptr;
		int sel = -1;                  // node->children の番号
		int from = -1;                 // 親の一覧 (バー) での番号
		int scroll = 0, content = 0;
		int arrow = 0;                 // 上下の送りの帯の高さ (0 = 全部入っている)
		bool reveal = false;           // sel が見えるように送る
		Area area;
		std::vector<Row> rows;
	};
	struct BarItem { int index; Area area; };
	enum { HoverDelay = 400, ScrollStep = 50, SlideTime = 120 };

	MenuNode* root_ = nullptr;
	std::vector<Level> path_;
	std::vector<BarItem> barItems_;
	bool bar_ = false;                 // バーで選んでいる (path_ が空でも)
	int barSel_ = -1, barHover_ = -1;
	int barUnit_ = 1;
	int RoundBar(int h) const { return (h + barUnit_ - 1) / barUnit_ * barUnit_; }
	bool temporary_ = false, popup_ = false, elsewhere_ = false;
	float slide_ = 1; uint64_t slideFrom_ = 0;
	int px_ = 0, py_ = 0; unsigned align_ = 0;
	bool keys_ = false, outline_ = false;   // & の下線を出す / 黒い枠で示す
	bool armed_ = false;
	uint64_t now_ = 0, hoverAt_ = 0, scrollAt_ = 0;
	int pending_ = -1;                 // 少し待って開く / 閉じる段
	int scrolling_ = 0;                // 送りの帯の上にいる向き
	unsigned version_ = 1;
	bool measureOnly_ = false;
	std::map<std::string, int> barWidth_;    // 文字の幅 (barScale_ のとき)
	float barScale_ = 0; int barLine_ = 0;
	Look look_;

	int BarAt(int x, int y) const;
	bool Hit(int x, int y, int& level, int& index) const;
	void OpenBarItem(int index, bool first);
	void OpenChild(size_t level, bool first);
	void Restore(size_t upto);
	void Choose(MenuNode& node);
	void Activate();
	int Step(const MenuNode& node, int from, int d) const;
	void Settle();
};

//---------------------------------------------------------------------------
//! @brief キーの割り当て。バーへ入る Alt・F10・Alt+文字・決めたキー、ショートカット、選んでいる間の操作
//
//   押下を Down に渡し、Pass 以外ならゲームへ渡さない。離したことをどう扱うかは呼ぶ側が決める。
class MenuKeys {
public:
	enum : int { Shift = 1, Alt = 2, Ctrl = 4, Super = 8 };
	enum class Kind {
		Other,
		Modifier,   //!< Shift / Ctrl など。Alt 以外の修飾キー
		Alt,
		F10,
		Move        //!< move に入れた操作 (方向・決定・取り消し・Home など)
	};
	struct Press {
		Kind kind = Kind::Other;
		Key move = Key::Ok;       //!< kind が Move のとき
		int key = 0, mods = 0;    //!< ショートカットと barKey を引くためのもの (MenuNode と同じ番号)
		bool repeat = false;
		std::string letter;       //!< 英数字のキーなら、その 1 字
	};
	enum class Result { Pass, Took, Shortcut };

	int barKey = 0;                             //!< バーを呼び出す・閉じるキー (0 = 無し)。修飾キーと一緒のときは働かない
	std::function<void(MenuNode&)> onShortcut;  //!< 選べるかどうかは受け取った側が見る (MenuNode::Reachable)

	Result Down(Menu& menu, const Press& press);
	//! @brief Alt を離した。単独で押していたらバーへ入る / 閉じる。true: メニューが使った
	bool AltUp(Menu& menu);
	//! @brief ほかの操作 (マウスのボタンなど) があった。Alt の単独押しではなくなる
	void Interrupt() { altAlone_ = false; }
private:
	bool altAlone_ = false;
};

//---------------------------------------------------------------------------
//! @brief 隠してあるバーを、画面の上端から下へ引いて出す動作の見分け
//
//   AtEdge の押下は、引いたのか分かるまでゲームへ渡さずに持っておき (Begin)、GiveBack になったら
//   (離したときも) 渡し直す。Open なら Menu::EnterBar(true)。
class MenuPull {
public:
	enum class Step { Wait, Open, GiveBack };
	static bool AtEdge(const Menu& menu, int y, float scale);
	void Begin(int x, int y, uint64_t now) { x_ = x; y_ = from_ = y; at_ = now; }
	Step Move(int x, int y, float scale, uint64_t now);
	//! @brief 動かないまま時間が過ぎたか (長押し)
	bool Expired(uint64_t now) const { return now - at_ >= WaitTime; }
private:
	enum { WaitTime = 250 };   // ms
	int x_ = 0, y_ = 0, from_ = 0;
	uint64_t at_ = 0;
};

} } // namespace kzpocket::dialog
