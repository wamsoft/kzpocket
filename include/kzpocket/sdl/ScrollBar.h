// つかんで動かすスクロールバーの寸法。描くのと、イベントを受けるのは持ち主がする。長さは論理 px
#pragma once

#include <algorithm>

namespace kzpocket::sdl {

struct ScrollBar {
	static constexpr float kThick = 14;       ///< 帯の太さ
	static constexpr float kMinThumb = 28;

	bool vertical = true;
	float x = 0, y = 0, w = 0, h = 0;         ///< 帯の範囲
	double view = 0, content = 0, pos = 0;    ///< 見えている長さ・全体の長さ・今の位置

	bool Visible() const { return content > view + 0.5; }
	bool Contains(float px, float py) const { return Visible() && px >= x && px < x + w && py >= y && py < y + h; }
	float Track() const { return vertical ? h : w; }
	float Thumb() const {
		return std::min(Track(), std::max(kMinThumb, static_cast<float>(Track() * view / std::max(1.0, content))));
	}
	/// つまみの端 (帯の頭から)
	float ThumbAt() const {
		return (Track() - Thumb()) * static_cast<float>(std::clamp(pos / std::max(1.0, content - view), 0.0, 1.0));
	}
	/// つまみの端が at に来る位置
	double PosAt(float at) const {
		const float room = Track() - Thumb();
		return room <= 0 ? 0.0 : std::clamp(static_cast<double>(at) / room, 0.0, 1.0) * (content - view);
	}
	/// 帯の頭からの距離
	float Along(float px, float py) const { return vertical ? py - y : px - x; }
};

} // namespace kzpocket::sdl
