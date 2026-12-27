//---------------------------------------------------------------------------
//!@file 画面の定義と、部品の値を表す型
//
// スクリプトの値はこの型に直して渡す。整数と実数は分けて持つ (スクリプトによっては違いが見えるため)。
//---------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kzpocket { namespace dialog {

//! @brief 絵。画素は 1 つ 32 bit の 0xaarrggbb で、アルファは掛けていない値。左上から詰めて並べる
struct ImageData {
	int w = 0, h = 0;
	std::vector<uint32_t> pixels;
};

class Value {
public:
	enum class Type { None, Int, Real, String, Array, Dict, Image };

	Value() = default;
	Value(bool v) : type_(Type::Int), int_(v) {}
	Value(int v) : type_(Type::Int), int_(v) {}
	Value(int64_t v) : type_(Type::Int), int_(v) {}
	Value(double v) : type_(Type::Real), real_(v) {}
	Value(const char* v) : Value(std::string(v)) {}
	Value(std::string v);
	//! @brief 文字を数として読んだ値も渡す (スクリプトの言語の読み方に合わせるとき)
	Value(std::string v, double number) : type_(Type::String), real_(number), text_(std::move(v)) {}
	Value(std::shared_ptr<const ImageData> v) : type_(Type::Image), image_(std::move(v)) {}
	static Value MakeArray(std::vector<Value> items = {}) { Value v; v.type_ = Type::Array; v.items_ = std::move(items); return v; }
	static Value MakeDict() { Value v; v.type_ = Type::Dict; return v; }

	Type GetType() const { return type_; }
	bool IsNone() const { return type_ == Type::None; }
	//! @brief 配列・辞書・絵か
	bool IsObject() const { return type_ == Type::Array || type_ == Type::Dict || type_ == Type::Image; }

	//! @brief 辞書の項目。無いか None なら null
	const Value* Get(const char* name) const;
	Value& Set(const char* name, Value v);
	const std::vector<Value>& Items() const { return items_; }
	const std::shared_ptr<const ImageData>& Image() const { return image_; }

	//! @brief 文字にした値。数は、整数なら 10 進、実数なら有効 15 桁 (0 は "+0.0" か "-0.0")
	std::string Text() const;
	double Number() const;
	int Int() const;
	bool Truthy() const;   //!< 文字は、数として読んだ整数の部分が 0 でなければ真

private:
	Type type_ = Type::None;
	int64_t int_ = 0;
	double real_ = 0;
	std::string text_;
	std::vector<Value> items_;
	std::vector<std::string> names_;   // 辞書のとき。items_ と同じ並び
	std::shared_ptr<const ImageData> image_;
};

} } // namespace kzpocket::dialog
