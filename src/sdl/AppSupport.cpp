#include <kzpocket/sdl/AppSupport.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#endif

namespace fs = std::filesystem;

namespace kzpocket::sdl {
namespace {

std::string utf8(const fs::path &p) {
	const auto s = p.u8string();
	return std::string(s.begin(), s.end());
}

fs::path pathOf(const std::string &s) {
#if defined(__cpp_char8_t)
	return fs::path(std::u8string(s.begin(), s.end()));
#else
	return fs::u8path(s);
#endif
}

} // namespace

std::string findAppRoot(const std::string &marker, int maxUp) {
	const char *base = SDL_GetBasePath();
	if (!base) return std::string();
	fs::path p = pathOf(base);
	for (int i = 0; i <= maxUp && !p.empty(); ++i) {
		std::error_code ec;
		if (fs::exists(p / pathOf(marker), ec)) return utf8(p);
		const fs::path parent = p.parent_path();
		if (parent == p) break;
		p = parent;
	}
	return std::string();
}

std::string prefDir(const std::string &root, const char *org, const char *app) {
	if (!root.empty()) {
		std::error_code ec;
		const fs::path r = pathOf(root);
		if (fs::exists(r / "portable.txt", ec)) {
			const fs::path dir = r / "settings";
			fs::create_directories(dir, ec);
			return fs::is_directory(dir, ec) ? utf8(dir) : std::string();
		}
	}
	char *pref = SDL_GetPrefPath(org, app);
	if (!pref) return std::string();
	std::string s(pref);
	SDL_free(pref);
	while (!s.empty() && (s.back() == '/' || s.back() == '\\')) s.pop_back();
	return s;
}

std::string preferredLanguage() {
	std::string lang = "en";
	int n = 0;
	if (SDL_Locale **locs = SDL_GetPreferredLocales(&n)) {
		if (n > 0 && locs[0] && locs[0]->language && std::string(locs[0]->language) == "ja") lang = "ja";
		SDL_free(locs);
	}
	return lang;
}

void attachParentConsole() {
#ifdef _WIN32
	auto missing = [](DWORD which) {
		const HANDLE h = GetStdHandle(which);
		return h == nullptr || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN;
	};
	const bool needOut = missing(STD_OUTPUT_HANDLE);
	const bool needErr = missing(STD_ERROR_HANDLE);
	if (!needOut && !needErr) return;
	if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
	FILE *f = nullptr;
	if (needOut) freopen_s(&f, "CONOUT$", "w", stdout);
	if (needErr) freopen_s(&f, "CONOUT$", "w", stderr);
	SetConsoleOutputCP(CP_UTF8);
#endif
}

std::string urlScheme(const std::string &url) {
	const size_t colon = url.find(':');
	if (colon == std::string::npos || colon == 0) return std::string();
	std::string s = url.substr(0, colon);
	for (char c : s) {
		const unsigned char u = static_cast<unsigned char>(c);
		if (!(std::isalnum(u) || c == '+' || c == '-' || c == '.')) return std::string();
	}
	if (!std::isalpha(static_cast<unsigned char>(s[0]))) return std::string();
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return s;
}

bool openUrlSafe(const std::string &url) {
	const std::string scheme = urlScheme(url);
	if (scheme != "http" && scheme != "https" && scheme != "mailto") return false;
	return SDL_OpenURL(url.c_str());
}

//------------------------------------------------------------------------------
// NativeDialogs
//------------------------------------------------------------------------------
namespace {

struct DialogCall {
	Uint32 eventType;
	int request;
};

void SDLCALL onDialog(void *userdata, const char *const *files, int) {
	DialogCall *call = static_cast<DialogCall *>(userdata);
	auto *paths = new std::vector<std::string>();
	if (files) {
		for (const char *const *f = files; *f; ++f) paths->emplace_back(*f);
	}
	SDL_Event e{};
	e.type = call->eventType;
	e.user.code = call->request;
	e.user.data1 = paths;
	if (!SDL_PushEvent(&e)) delete paths;
	delete call;
}

} // namespace

NativeDialogs::NativeDialogs() {
	eventType_ = SDL_RegisterEvents(1);
	if (eventType_ == 0) throw std::runtime_error("SDL_RegisterEvents failed");
}

void NativeDialogs::openFile(SDL_Window *win, int request, const SDL_DialogFileFilter *filters, int nfilters,
                             const char *defaultLocation, bool many) {
	SDL_ShowOpenFileDialog(&onDialog, new DialogCall{eventType_, request}, win, filters, nfilters, defaultLocation,
	                       many);
}

void NativeDialogs::saveFile(SDL_Window *win, int request, const SDL_DialogFileFilter *filters, int nfilters,
                             const char *defaultLocation) {
	SDL_ShowSaveFileDialog(&onDialog, new DialogCall{eventType_, request}, win, filters, nfilters, defaultLocation);
}

void NativeDialogs::openFolder(SDL_Window *win, int request, const char *defaultLocation, bool many) {
	SDL_ShowOpenFolderDialog(&onDialog, new DialogCall{eventType_, request}, win, defaultLocation, many);
}

bool NativeDialogs::take(const SDL_Event &e, Result &out) const {
	if (e.type != eventType_) return false;
	out.request = e.user.code;
	auto *paths = static_cast<std::vector<std::string> *>(e.user.data1);
	out.paths = paths ? std::move(*paths) : std::vector<std::string>{};
	delete paths;
	return true;
}

//------------------------------------------------------------------------------
// 窓
//------------------------------------------------------------------------------
void AppWindow::destroy() {
	if (renderer) SDL_DestroyRenderer(renderer);
	if (window) SDL_DestroyWindow(window);
	if (surface) SDL_DestroySurface(surface);
	renderer = nullptr;
	window = nullptr;
	surface = nullptr;
}

AppWindow createAppWindow(const AppWindowOptions &opt) {
	AppWindow w;
	// 窓の大きさは窓の座標で渡す。Windows では窓の座標 = 画素なので、論理の大きさに主ディスプレイの倍率を掛ける
	// (macOS は窓の座標が論理のままで、内容の倍率は 1)
	float s0 = 1.0f;
	if (opt.forceScale > 0.0f) s0 = opt.forceScale;
	else if (opt.scaleByDisplay) s0 = std::max(1.0f, SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
	const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
	w.window = SDL_CreateWindow(opt.title, static_cast<int>(opt.width * s0), static_cast<int>(opt.height * s0), flags);
	if (!w.window) throw std::runtime_error(std::string("SDL_CreateWindow: ") + SDL_GetError());
	SDL_SetWindowMinimumSize(w.window, static_cast<int>(opt.minWidth * s0), static_cast<int>(opt.minHeight * s0));
#if !defined(_WIN32) && !defined(__APPLE__)
	if (opt.linuxIcon) {
		if (SDL_Surface *icon = SDL_LoadBMP(opt.linuxIcon)) {
			SDL_SetWindowIcon(w.window, icon);
			SDL_DestroySurface(icon);
		}
	}
#endif
	w.renderer = SDL_CreateRenderer(w.window, nullptr);
	if (!w.renderer) {
		const std::string err = SDL_GetError();
		w.destroy();
		throw std::runtime_error("SDL_CreateRenderer: " + err);
	}
	if (opt.vsync) SDL_SetRenderVSync(w.renderer, 1);
	return w;
}

AppWindow createSnapshotTarget(int width, int height) {
	AppWindow w;
	w.surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_ARGB8888);
	if (!w.surface) throw std::runtime_error(std::string("SDL_CreateSurface: ") + SDL_GetError());
	w.renderer = SDL_CreateSoftwareRenderer(w.surface);
	if (!w.renderer) {
		const std::string err = SDL_GetError();
		w.destroy();
		throw std::runtime_error("SDL_CreateSoftwareRenderer: " + err);
	}
	return w;
}

bool saveSnapshotBmp(const AppWindow &w, const std::string &path) {
	if (!w.surface || !w.renderer) return false;
	SDL_RenderPresent(w.renderer);
	return SDL_SaveBMP(w.surface, path.c_str());
}

} // namespace kzpocket::sdl
