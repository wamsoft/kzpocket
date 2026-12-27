//---------------------------------------------------------------------------
//!@file 箱と文字の並びを PocketJS で画素にする部分 (Screen.h)
//---------------------------------------------------------------------------
#include "kzpocket/dialog/Screen.h"

#include "kzpocket/PocketView.h"
#include "kzpocket/Utf.h"
#include <pocket/spec.h>
#include "../../dialog_ui/host/export/pocket_profile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace kzpocket { namespace dialog {

namespace {

// PocketJS は 100% の大きさ (12 / 14 / 16px) の文字を並べているつもりで、寸法と画像だけが表示倍率ぶん大きい。
// 箱の座標は C++ が物理 px で渡すので、文字の原点は動かさない
class ScaledText : public TextSource, public TextMeasure {
public:
	explicit ScaledText(std::shared_ptr<ShapedTextSource> text) : source_(std::move(text)), text_(*source_) {}
	void SetScale(float s) { scale_ = s; }

	void Measure(const std::string& utf8, uint32_t slot, float tracking, float lineHeight, float& w, float& h) override
	{
		text_.Measure(utf8, slot, tracking, lineHeight, w, h);
		w = std::ceil(w * scale_) + 1; h = std::ceil(h * scale_);
	}
	void Wrap(const std::string& utf8, uint32_t slot, float maxWidth, std::vector<uint32_t>& breaks) override
	{
		text_.Wrap(utf8, slot, maxWidth / scale_, breaks);
	}
	bool LayoutGlyphs(const pocket_draw_op* op, float scale, std::vector<Glyph>& out, uint32_t& color) override
	{
		if (!text_.LayoutGlyphs(op, scale * scale_, out, color)) return false;
		float origin[2];
		memcpy(origin, &op->words[2], sizeof(origin));
		int dx = (int)std::floor(origin[0] * scale * (scale_ - 1) + 0.5f);
		int dy = (int)std::floor(origin[1] * scale * (scale_ - 1) + 0.5f);
		for (auto& g : out) { g.x -= dx; g.y -= dy; }
		return true;
	}

	int Width(const std::string& utf8, int size, bool bold) override
	{
		// 100% の幅の定数倍ではずれる (描く大きさは整数 px に丸められ、送り幅も書体によって比例しない)
		float w = 0;
		for (size_t p = 0; p <= utf8.size();) {
			size_t e = std::min(utf8.find('\n', p), utf8.size());
			w = std::max(w, text_.LineWidth(utf8.substr(p, e - p), DrawnPx(size)));
			p = e + 1;
		}
		return (int)std::ceil(w) + 1;
	}
	std::vector<std::string> Wrap(const std::string& utf8, int size, bool bold, int maxWidth) override
	{
		std::vector<std::string> lines;
		size_t start = 0;
		for (;;) {
			size_t nl = utf8.find('\n', start);
			std::string line = utf8.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
			const std::u16string w = Utf8ToUtf16(line);
			std::vector<std::string> parts;
			// 折り返しは 100% の幅で決まるので、描く幅がはみ出したら、その分だけ狭めてやり直す
			float room = (float)maxWidth;
			for (int retry = 0; retry < 4 && room > 0; retry++) {
				std::vector<uint32_t> breaks;
				Wrap(line, Slot(size, bold), room, breaks);
				parts.clear();
				int widest = 0;
				size_t from = 0;
				for (size_t i = 0; i <= breaks.size(); i++) {
					size_t to = i < breaks.size() ? breaks[i] : w.size();
					std::string part = Utf16ToUtf8(w.substr(from, to - from).c_str());
					widest = std::max(widest, Width(part, size, bold));
					parts.push_back(part);
					from = to;
				}
				if (widest <= maxWidth) break;
				room -= widest - maxWidth;
			}
			lines.insert(lines.end(), parts.begin(), parts.end());
			if (nl == std::string::npos) return lines;
			start = nl + 1;
		}
	}
	int LineHeight(int size) override
	{
		return (int)std::ceil(SizePx(size) * 1.25f * scale_);
	}

private:
	static int SizePx(int size) { static const int px[] = { 12, 14, 16 }; return px[size]; }
	int DrawnPx(int size) const { return (int)std::floor(SizePx(size) * scale_ + 0.5f); }   // LayoutGlyphs の丸め方
	static uint32_t Slot(int size, bool bold) { return (uint32_t)size + (bold ? 7 : 0); }   // kzpocket の SlotStyle
	std::shared_ptr<ShapedTextSource> source_;
	ShapedTextSource& text_;
	float scale_ = 1;
};

//---------------------------------------------------------------------------
void AppendJsonString(std::string& out, const std::string& s)
{
	out += '"';
	for (unsigned char c : s) {
		if (c == '"' || c == '\\') { out += '\\'; out += (char)c; }
		else if (c < 0x20) { char tmp[8]; snprintf(tmp, sizeof(tmp), "\\u%04x", c); out += tmp; }
		else out += (char)c;
	}
	out += '"';
}

void AppendRect(std::string& out, int x, int y, int w, int h)
{
	char tmp[96];
	snprintf(tmp, sizeof(tmp), "\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d", x, y, w, h);
	out += tmp;
}

std::string FrameJson(const Frame& f, int width, int height)
{
	std::string out = "{\"type\":\"state\",\"value\":{\"w\":" + std::to_string(width) + ",\"h\":" + std::to_string(height) + ",\"bg\":";
	AppendJsonString(out, f.bg);
	out += ",\"groups\":[";
	bool firstGroup = true;
	for (const auto& g : f.groups) {
		out += firstGroup ? "{" : ",{"; firstGroup = false;
		AppendRect(out, g.x, g.y, g.w, g.h);
		out += ",\"items\":[";
		bool first = true;
		for (const auto& i : g.items) {
			out += first ? "{" : ",{"; first = false;
			AppendRect(out, i.x, i.y, i.w, i.h);
			if (!i.bg.empty()) { out += ",\"bg\":"; AppendJsonString(out, i.bg); }
			if (i.radius) out += ",\"r\":" + std::to_string(i.radius);
			if (i.borderWidth) { out += ",\"bw\":" + std::to_string(i.borderWidth) + ",\"bc\":"; AppendJsonString(out, i.border); }
			if (!i.text.empty()) {
				out += ",\"t\":"; AppendJsonString(out, i.text);
				out += ",\"c\":"; AppendJsonString(out, i.color);
				out += ",\"s\":" + std::to_string(i.size);
				if (i.bold) out += ",\"b\":true";
			}
			out += "}";
		}
		out += "]}";
	}
	return out + "]}}";
}

} // anonymous

//---------------------------------------------------------------------------
struct Screen::Impl {
	ScreenLogic& logic;
	ScaledText text;
	std::function<void(const std::function<void()>&)> run;
	std::unique_ptr<PocketView> view;   // 触るのは run の中だけ
	int width = 1, height = 1;
	float scale = 1;
	bool dark = false;
	bool resized = true;
	std::string last;
	const uint8_t* pixels = nullptr;
	size_t stride = 0;
	bool flushed = false;

	Impl(ScreenLogic& l, ScreenHost host) : logic(l), text(std::move(host.text)), run(std::move(host.run))
	{
		if (!run) run = [](const std::function<void()>& f) { f(); };
		run([&] {
			view.reset(new PocketView(KZPOCKET_PROFILE(pocket_profile), &text, std::move(host.package),
				[this](int, int, int, int, const uint8_t* p, size_t s) { pixels = p; stride = s; flushed = true; }));
		});
	}
	~Impl() { run([this] { view.reset(); }); }
};

Screen::Screen(ScreenLogic& logic, ScreenHost host)
{
	if (!host.text) throw std::runtime_error("no text source is given");
	impl_.reset(new Impl(logic, std::move(host)));
}
Screen::~Screen() = default;
int Screen::Width() const { return impl_->width; }
int Screen::Height() const { return impl_->height; }
const uint8_t* Screen::Pixels() const { return impl_->pixels; }
size_t Screen::Stride() const { return impl_->stride; }
ScreenLogic& Screen::Logic() { return impl_->logic; }

void Screen::Resize(int width, int height, float scale, bool dark)
{
	width = width < 1 ? 1 : width > MaxWidth ? MaxWidth : width;
	height = height < 1 ? 1 : height > MaxHeight ? MaxHeight : height;
	if (!(scale > 0)) scale = 1;
	if (width == impl_->width && height == impl_->height && scale == impl_->scale && dark == impl_->dark) return;
	impl_->width = width; impl_->height = height; impl_->dark = dark;
	impl_->scale = scale;
	impl_->text.SetScale(scale);
	impl_->resized = true;
}

bool Screen::Update()
{
	Frame frame;
	impl_->logic.Layout(impl_->width, impl_->height, impl_->scale, impl_->dark, impl_->text, frame);
	std::string json = FrameJson(frame, impl_->width, impl_->height);
	if (json == impl_->last && !impl_->resized) return false;
	impl_->last = json;
	impl_->resized = false;
	impl_->flushed = false;
	bool ok = true;
	impl_->run([&] {
		impl_->view->Post(json);
		// 届いた状態が画素になるまで進める (受け取り → 配置 → 描画で数 tick)
		for (int i = 0; i < 4 && ok; i++) ok = impl_->view->Tick();
	});
	if (!ok) throw std::runtime_error("the PocketJS runtime failed");
	return impl_->flushed;
}

} } // namespace kzpocket::dialog
