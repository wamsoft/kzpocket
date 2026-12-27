//---------------------------------------------------------------------------
//!@file ほかの画面に重ねて出す画面の中身と、重ねる画像を作る部分
//---------------------------------------------------------------------------
#pragma once

#include "A11y.h"
#include "Screen.h"

namespace kzpocket { namespace dialog {

//! @brief 画素の上に重ねる 1 色の絵 (一覧の行に描いた文字など) か、色つきの絵
struct Mask {
	Area clip;                      //!< この中だけに描く
	int x = 0, y = 0, w = 0, h = 0;
	const uint8_t* alpha = nullptr; //!< w * h の濃さ。次の Layout まで有効
	uint32_t color = 0;             //!< 0xrrggbb
	const uint32_t* pixels = nullptr;   //!< 色つきの絵 (0xaarrggbb、アルファは掛けていない値)。あれば alpha と color は使わない
	int serial = 0;                 //!< 中身が変わると変わる番号
	bool operator==(const Mask& o) const
	{
		return serial == o.serial && x == o.x && y == o.y && w == o.w && h == o.h && color == o.color && clip == o.clip;
	}
};

//! @brief パッドの、決定・取り消し・方向のほかのボタン。位置で呼ぶ (North = 上の面ボタン)
enum class PadButton { West, North, LeftShoulder, RightShoulder, Start };

//! @brief 重ねて出す画面の中身。座標は描画面の物理 px
class OverlayLogic : public ScreenLogic {
public:
	//! @brief 塗る範囲 (直前の Layout のもの)。この外は後ろの画面が見える
	virtual const std::vector<Area>& OpaqueRects() const = 0;
	//! @brief OpaqueRects の 1 つ目の範囲に重ねる絵。2 つ目から (開いた選択肢) には隠れる
	virtual const std::vector<Mask>& Masks() const { static const std::vector<Mask> none; return none; }
	//! @brief 毎フレーム、入力を渡し終えてから呼ぶ。スクリプトを動かしてよい
	virtual void Idle() {}
	virtual bool Dark() const = 0;
	//! @brief 後ろの画面を暗くするか
	virtual bool Dim() const { return true; }
	//! @brief 文字を入力中なら欄の矩形と、欄の左端からカーソルまでの幅
	virtual bool Caret(Area& area, int& cursor) const = 0;
	virtual void OnDelete() = 0;
	//! 次の OnKey / OnPointer で、範囲を選ぶか (Shift)・選んだものに足すか (Ctrl)
	virtual void SetModifiers(bool extend, bool toggle) = 0;
	virtual void SelectAll() = 0;
	//! 入力欄で選んでいる文字。cut なら消す
	virtual std::string TakeSelection(bool cut) = 0;
	//! @brief 溜めた通知を出す (スクリプトが動くので、入力の処理が終わってから呼ぶ)
	virtual void FlushActions() = 0;
	//! @brief 決定・取り消し・方向のほかのボタンを画面が使うとき。true: 処理した
	virtual bool OnPad(PadButton) { return false; }
	//! @brief 入力中の欄の文字を、画面のキーボードで打ち替える
	virtual void OpenKeyboard() {}
	//! @brief 読み上げソフトに見せる部品の一覧。false: 無い
	virtual bool A11yTree(a11y::snapshot&) { return false; }
	//! @brief 読み上げソフトからの操作
	virtual void A11yPerform(a11y::node_id, a11y::action, const a11y::action_arg&) {}
};

//---------------------------------------------------------------------------
//! @brief 塗る範囲を切り抜き、絵を重ねて、1 枚の画像にする。塗る範囲の外は透明
//
//   screen.Update() のあとに Prepare → 真なら Bounds() の大きさの置き場を用意して Draw。
//   偽なら前に描いた画像のままでよい。画像は Bounds() の位置に置く。
class Composer {
public:
	enum class Format { Argb, Rgba };   //!< Argb: 32 bit の 0xaarrggbb / Rgba: R, G, B, A の順の byte

	//! @param changed screen.Update() の戻り値
	bool Prepare(const Screen& screen, const OverlayLogic& logic, bool changed);
	const Area& Bounds() const { return bounds_; }   //!< 大きさが 0 なら、出すものが無い
	//! @brief Bounds().w * Bounds().h 画素を書く。書くまでは、次の Prepare も真になる
	void Draw(const Screen& screen, const OverlayLogic& logic, uint32_t* to, Format format = Format::Argb);
	//! @brief 前に描いた画像を捨てたとき
	void Reset() { drawn_ = false; }

private:
	Area bounds_;
	std::vector<Area> opaque_;
	bool drawn_ = false;
	Area shown_;
	std::vector<Area> shownOpaque_;
	std::vector<Mask> shownMasks_;
};

} } // namespace kzpocket::dialog
