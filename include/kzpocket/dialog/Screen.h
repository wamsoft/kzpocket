//---------------------------------------------------------------------------
//!@file 箱と文字の並びを PocketJS で画素にする部分
//
// 画面の中身 (ScreenLogic) は «箱と文字の並び» と入力の処理だけを持ち、窓も PocketJS も知らない。
// Screen がそれを画素 (RGBA) にする。描画は CPU だけ。座標はすべて物理 px。
//
// このフォルダは特定のエンジンに依らない (使うのは標準ライブラリと kzpocket だけ)。
// 文字・スレッド・時刻など、環境ごとに違うものは呼ぶ側から受け取る。設計: docs/ダイアログの使い方.md
//---------------------------------------------------------------------------
#pragma once

#include "../ShapedTextSource.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace kzpocket { namespace dialog {

enum TextSize { TextSmall = 0, TextNormal = 1, TextLarge = 2 };   //!< 12 / 14 / 16 px (100% のとき)

//! @brief 画面に置くもの 1 つ (箱か文字。両方でもよい)
struct Item {
	int x = 0, y = 0, w = 0, h = 0;
	std::string bg;                 //!< 塗り ("#rrggbb"。空 = 塗らない)
	int radius = 0;
	std::string border; int borderWidth = 0;
	std::string text; std::string color;
	int size = TextNormal;
	bool bold = false;
};
//! @brief 中身を切り取る箱。中の座標はこの箱の左上から
struct Group {
	int x = 0, y = 0, w = 0, h = 0;
	std::vector<Item> items;
};
struct Frame {
	std::string bg;
	std::vector<Group> groups;
};

struct Area {
	int x = 0, y = 0, w = 0, h = 0;
	bool Has(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
	bool operator==(const Area& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
	bool operator!=(const Area& o) const { return !(*this == o); }
};

//---------------------------------------------------------------------------
//! @brief 文字の寸法 (物理 px。表示倍率を掛けた後)
class TextMeasure {
public:
	virtual int Width(const std::string& utf8, int size, bool bold) = 0;
	//! @brief 幅 maxWidth で折り返した行 (改行も分ける。禁則つき)
	virtual std::vector<std::string> Wrap(const std::string& utf8, int size, bool bold, int maxWidth) = 0;
	//! @brief 1 行の高さ
	virtual int LineHeight(int size) = 0;
protected:
	~TextMeasure() = default;
};

enum class Key { Up, Down, Left, Right, Ok, Back, Next, Prev, PageUp, PageDown, Home, End, Erase };

//---------------------------------------------------------------------------
//! @brief 画面の中身
class ScreenLogic {
public:
	virtual ~ScreenLogic() = default;
	virtual std::string Title() const = 0;
	//! @brief 今の状態を並べる。scale は表示倍率 (1.0 = 100%)。
	//!        text は画面 (Screen) のもので、画面があるあいだ有効
	virtual void Layout(int width, int height, float scale, bool dark, TextMeasure& text, Frame& out) = 0;
	//! @brief 入力。座標は直前の Layout のもの
	virtual void OnKey(Key key) = 0;
	virtual void OnPointer(int x, int y, bool down) = 0;   //!< 押していなくても、動くたびに呼ぶ
	virtual void OnScroll(int x, int y, int dy) = 0;       //!< dy が正で下へ (物理 px)
	virtual void OnText(const std::string& utf8) = 0;
	virtual void OnCloseRequest() = 0;                     //!< 窓の閉じるボタンなど
	virtual bool WantsText() const = 0;                    //!< 文字の入力欄に焦点がある
	virtual bool Done() const = 0;
};

//---------------------------------------------------------------------------
//! @brief 呼ぶ側が用意するもの
struct ScreenHost {
	//! 必須。文字の口 (GlyphwareTextSource など)。どの書体を使うかも実装側が決める。
	//! PocketJS を動かすスレッドからも呼ばれる (同時には呼ばれない)
	std::shared_ptr<ShapedTextSource> text;
	std::vector<uint8_t> package;   //!< 必須。画面のデータ (userconf.pkb の中身)
	//! 渡した関数を実行し、終わるまで待つ。例外は呼んだ側へ投げ直すこと。空なら呼んだスレッドで動かす。
	//! QuickJS は呼んだスレッドのスタックを使う。残りが 1 MB ほどの環境では、4 MB ほど持つ専用のスレッドで
	//! 動かす (画面どうしで 1 本を共有してよい)
	std::function<void(const std::function<void()>&)> run;
};

//---------------------------------------------------------------------------
//! @brief 画面の中身を画素にする
class Screen {
public:
	enum { MaxWidth = 3840, MaxHeight = 2160 };

	//! @brief 用意できなければ std::runtime_error を投げる。logic は Screen より長く生きること
	Screen(ScreenLogic& logic, ScreenHost host);
	~Screen();

	//! @brief 大きさ (物理 px。MaxWidth x MaxHeight まで) と表示倍率
	void Resize(int width, int height, float scale, bool dark);
	//! @brief 今の状態で描き直す。画素が変わったら true。描けなければ std::runtime_error
	bool Update();

	int Width() const;
	int Height() const;
	//! @brief RGBA8888 の画素 (左上が画面の左上)。Update のあとに読む
	const uint8_t* Pixels() const;
	size_t Stride() const;
	ScreenLogic& Logic();

	Screen(const Screen&) = delete;
	Screen& operator=(const Screen&) = delete;
private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} } // namespace kzpocket::dialog
