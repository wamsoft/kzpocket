#include <kzpocket/sdl/SdlUiLayer.h>

#include <kzpocket/GlyphwareTextSource.h>
#include <kzpocket/PocketGpu.h>
#include <kzpocket/sdl/SdlMesh2D.h>

#include <limits>
#include <stdexcept>

namespace kzpocket::sdl {
namespace {

void pocketLog(int level, const char *message) {
	if (level <= 1) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "pocket: %s", message);
	else SDL_Log("pocket: %s", message);
}

bool loadFile(const std::string &path, std::vector<uint8_t> &out) {
	size_t size = 0;
	void *data = SDL_LoadFile(path.c_str(), &size);
	if (!data) return false;
	out.assign(static_cast<const uint8_t *>(data), static_cast<const uint8_t *>(data) + size);
	SDL_free(data);
	return true;
}

std::vector<uint8_t> loadPackage(const std::string &pkb) {
	std::vector<uint8_t> package;
	if (!loadFile(pkb, package)) throw std::runtime_error("cannot read UI package: " + pkb);
	return package;
}

} // namespace

SdlUiLayer::SdlUiLayer(SDL_Renderer *renderer, const Profile &profile, const std::string &pkb,
                       const std::vector<std::string> &fonts)
	: SdlUiLayer(renderer, profile, loadPackage(pkb), fonts) {}

SdlUiLayer::SdlUiLayer(SDL_Renderer *renderer, const Profile &profile, std::vector<uint8_t> package,
                       const std::vector<std::string> &fonts) {
	std::vector<std::shared_ptr<glyphware::Face>> faces;
	for (const std::string &path : fonts) {
		std::vector<uint8_t> bytes;
		if (!loadFile(path, bytes)) continue;
		if (auto face = GlyphwareTextSource::OpenFace(std::move(bytes), path)) faces.push_back(face);
	}
	if (faces.empty()) throw std::runtime_error("no usable UI font");

	SetLogFunc(&pocketLog);
	text_ = std::make_unique<GlyphwareTextSource>(std::move(faces));
	view_ = std::make_unique<PocketView>(profile, text_.get(), std::move(package), PocketView::FlushFunc{},
	                                     sdlMesh2DApi(renderer));
	// 背景を塗らない (本文の上に重ねる)
	view_->SetTransparent(true);
}

SdlUiLayer::~SdlUiLayer() {
	view_.reset();
	text_.reset();
}

bool SdlUiLayer::SetState(const std::string &valueJson) {
	std::string line = "{\"type\":\"state\",\"value\":" + valueJson + "}";
	if (line == lastState_) return false;
	view_->Post(line);
	lastState_ = std::move(line);
	return true;
}

void SdlUiLayer::SetPointer(float x, float y, bool down) { view_->SetPointer(x, y, down); }

void SdlUiLayer::AddScroll(float dx, float dy) { view_->AddScroll(dx, dy); }

float SdlUiLayer::TextWidth(const std::string &utf8, uint32_t slot) const {
	if (utf8.empty()) return 0.0f;
	float w = 0.0f, h = 0.0f;
	text_->Measure(utf8, slot, 0.0f, std::numeric_limits<float>::quiet_NaN(), w, h);
	return w;
}

bool SdlUiLayer::Tick() { return view_->Tick(); }

void SdlUiLayer::Draw(float scale) { view_->DrawGpu(0.0f, 0.0f, scale); }

bool SdlUiLayer::Receive(std::string &line) { return view_->Receive(line); }

} // namespace kzpocket::sdl
