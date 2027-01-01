//---------------------------------------------------------------------------
//!@file 読み上げソフト (スクリーンリーダー) に見せる部品の一覧
//
// OS や読み上げの部品には依らない。呼ぶ側が、使っている仕組みの形に直して渡す。
//---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace kzpocket { namespace dialog { namespace a11y {

enum class role : uint8_t {
	none,      // 部品として出さない (中身は親へ繰り上げる)
	generic,   // まとめるだけ
	window, dialog, label, heading, image, button, toggle_button, check_box, radio_button, tab, slider,
	spin_button,            // 並びから 1 つを順に選ぶ
	menu_item, text_input, multiline_text_input, progress_indicator,
	status,                 // 変わったら読む文
	list, list_item,
	combo_box,              // 押すと一覧が開く。値は選んでいるもの
	menu_bar,               // menu_item の並び
	menu,                   // 開いているメニュー。子は項目
	menu_item_check_box,
	menu_item_radio         // menu_item に印の付くもの (state::checked)
};
//! @brief "button"、"check_box" ("checkbox" も可)、"list" など。知らない名前なら無し
std::optional<role> role_from_name(const std::string& name);

enum class live : uint8_t { off, polite, assertive };

namespace state {
enum : uint32_t {
	focusable = 1u << 0, focused = 1u << 1, disabled = 1u << 2, checked = 1u << 3,
	selected = 1u << 4, expanded = 1u << 5, read_only = 1u << 6, modal = 1u << 7,
	has_popup = 1u << 8     // 下の一覧を持つメニューの項目 (開いているかは expanded)
};
}

enum class action : uint8_t { focus, click, increment, decrement, set_value, set_text_selection };
constexpr uint32_t bit(action a) { return 1u << (unsigned)a; }

struct rect { float left = 0, top = 0, right = 0, bottom = 0; };

//! @brief 入力欄の 1 行。文字は 1 字ごとの UTF-8 の長さと、行の左端からの位置・幅を持つ (改行も 1 字)
struct text_run {
	std::string text;
	rect bounds;
	std::vector<uint8_t> char_lengths;
	std::vector<float> char_positions, char_widths;
	std::vector<uint8_t> word_starts;   // 語の始まりの字の番号
};
struct text_position { uint32_t run = 0, index = 0; };   // text_runs の番号と、その中の字の番号
struct text_selection { text_position anchor, focus; };   // 選び始めた所と、カーソル

struct action_arg {
	std::optional<double> number;
	std::optional<std::string> text;
	std::optional<text_selection> selection;
};

using node_id = uint64_t;   // 画面の番号 << 48 | 部品の番号 << 24 | 選択肢の番号

struct node {
	node_id id = 0;
	a11y::role role = a11y::role::none;
	std::string name, description, value;
	std::string shortcut;               // どこからでも効くキー ("Ctrl+O")
	std::string access_key;             // メニューを開いている間に選ぶキー ("F")
	std::optional<double> num_value, num_min, num_max, num_step;
	uint32_t states = 0, actions = 0;
	a11y::live live = a11y::live::off;
	rect bounds;                        // 物理 px
	std::vector<node_id> children;
	std::string debug_id;               // 定義の id (確認用)
	std::vector<text_run> text_runs;    // 入力欄
	std::optional<text_selection> selection;
};

struct snapshot {
	node_id root = 0, focus = 0;
	std::vector<node> nodes;            // 根が先頭
};

} } } // namespace kzpocket::dialog::a11y
