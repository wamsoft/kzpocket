//---------------------------------------------------------------------------
//!@file 画面の定義と、部品の値を表す型 (Value.h)
//---------------------------------------------------------------------------
#include "kzpocket/dialog/Value.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace kzpocket { namespace dialog {

Value::Value(std::string v) : type_(Type::String), real_(strtod(v.c_str(), nullptr)), text_(std::move(v)) {}

const Value* Value::Get(const char* name) const
{
	for (size_t i = 0; i < names_.size(); i++) if (names_[i] == name) return items_[i].IsNone() ? nullptr : &items_[i];
	return nullptr;
}

Value& Value::Set(const char* name, Value v)
{
	for (size_t i = 0; i < names_.size(); i++) if (names_[i] == name) { items_[i] = std::move(v); return *this; }
	names_.push_back(name);
	items_.push_back(std::move(v));
	return *this;
}

std::string Value::Text() const
{
	switch (type_) {
	case Type::Int: return std::to_string(int_);
	case Type::Real: {
		if (std::isnan(real_)) return "NaN";
		if (std::isinf(real_)) return real_ < 0 ? "-Infinity" : "+Infinity";
		if (real_ == 0) return std::signbit(real_) ? "-0.0" : "+0.0";
		char tmp[64];
		snprintf(tmp, sizeof(tmp), "%.15g", real_);
		return tmp;
	}
	case Type::String: return text_;
	default: return std::string();
	}
}

double Value::Number() const { return type_ == Type::Int ? (double)int_ : real_; }

int Value::Int() const
{
	if (type_ == Type::Int) return (int)int_;
	return real_ > -2147483649.0 && real_ < 2147483648.0 ? (int)real_ : 0;
}

bool Value::Truthy() const { return IsObject() || (type_ == Type::Int ? int_ != 0 : type_ == Type::String ? std::fabs(real_) >= 1 : real_ != 0); }

} } // namespace kzpocket::dialog
