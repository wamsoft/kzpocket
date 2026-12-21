#include <kzpocket/sdl/SdlMesh2D.h>

#include <kzgpu_mesh2d.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace kzpocket::sdl {
namespace {

struct Tex {
	SDL_Texture* tex = nullptr;
	uint32_t w = 0, h = 0;
};

struct State {
	SDL_Renderer* ren = nullptr;
	kzgpu_host_api api{};
	std::vector<SDL_Vertex> verts;
	std::vector<int> indices;
	std::vector<uint8_t> packed;
	bool warned = false;
};
State g;

void logMessage(int level, const char* message) {
	if (level >= KZGPU_LOG_ERROR) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", message);
	else if (level >= KZGPU_LOG_WARN) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s", message);
	else SDL_Log("%s", message);
}

void* getDevice() { return nullptr; }
uint32_t getShaderFormats() { return 0; }
int getCurrentTarget(kzgpu_texture_info*) { return 0; }
void* beginExternal() { return nullptr; }
void endExternal() {}

void* createTexture(uint32_t w, uint32_t h, uint32_t) {
	if (!g.ren || w == 0 || h == 0) return nullptr;
	SDL_Texture* t = SDL_CreateTexture(g.ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, (int)w, (int)h);
	if (!t) {
		SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "sdl_mesh2d: SDL_CreateTexture: %s", SDL_GetError());
		return nullptr;
	}
	SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
	SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
	// 中身は透明
	std::vector<uint8_t> zero(static_cast<size_t>(w) * h * 4, 0);
	SDL_UpdateTexture(t, nullptr, zero.data(), (int)(w * 4));
	auto* r = new Tex();
	r->tex = t;
	r->w = w;
	r->h = h;
	return r;
}

int updateTexture(void* texture, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const void* pixels, int32_t pitch,
				  uint32_t pixelFormat) {
	auto* t = static_cast<Tex*>(texture);
	if (!t || !pixels || w == 0 || h == 0 || x + w > t->w || y + h > t->h) return 0;
	const SDL_Rect rect{(int)x, (int)y, (int)w, (int)h};
	if (pixelFormat == KZGPU_MESH2D_PIXEL_RGBA) {
		return SDL_UpdateTexture(t->tex, &rect, pixels, pitch) ? 1 : 0;
	}
	// B,G,R,A → R,G,B,A
	g.packed.resize(static_cast<size_t>(w) * h * 4);
	const uint8_t* src = static_cast<const uint8_t*>(pixels);
	for (uint32_t row = 0; row < h; ++row) {
		const uint8_t* s = src + static_cast<std::ptrdiff_t>(row) * pitch;
		uint8_t* d = &g.packed[static_cast<size_t>(row) * w * 4];
		for (uint32_t i = 0; i < w; ++i) {
			d[i * 4 + 0] = s[i * 4 + 2];
			d[i * 4 + 1] = s[i * 4 + 1];
			d[i * 4 + 2] = s[i * 4 + 0];
			d[i * 4 + 3] = s[i * 4 + 3];
		}
	}
	return SDL_UpdateTexture(t->tex, &rect, g.packed.data(), (int)(w * 4)) ? 1 : 0;
}

void releaseTexture(void* texture) {
	auto* t = static_cast<Tex*>(texture);
	if (!t) return;
	if (t->tex) SDL_DestroyTexture(t->tex);
	delete t;
}

SDL_BlendMode blendFor(uint32_t mode) {
	switch (mode) {
	case KZGPU_MESH2D_BLEND_OPAQUE: return SDL_BLENDMODE_NONE;
	case KZGPU_MESH2D_BLEND_PREMULTIPLIED: return SDL_BLENDMODE_BLEND_PREMULTIPLIED;
	case KZGPU_MESH2D_BLEND_ADD_ALPHA: return SDL_BLENDMODE_ADD;
	case KZGPU_MESH2D_BLEND_ADD: return SDL_BLENDMODE_ADD_PREMULTIPLIED;
	case KZGPU_MESH2D_BLEND_ALPHA:
	default: return SDL_BLENDMODE_BLEND;
	}
}

int drawMesh(const kzgpu_mesh2d_batch* b) {
	if (!g.ren || !b || b->size < sizeof(kzgpu_mesh2d_batch) || b->itemSize < sizeof(kzgpu_mesh2d_item)) return 0;
	if (!b->positions || !b->indices || b->vertexCount == 0 || b->itemCount == 0) return 1;

	// 行列と不透明度を CPU で頂点に掛ける
	const float* m = b->matrix;
	const float opacity = std::clamp(b->opacity, 0.0f, 1.0f);
	g.verts.resize(b->vertexCount);
	for (uint32_t i = 0; i < b->vertexCount; ++i) {
		const float x = b->positions[i * 2], y = b->positions[i * 2 + 1];
		SDL_Vertex& v = g.verts[i];
		v.position.x = m[0] * x + m[2] * y + m[4];
		v.position.y = m[1] * x + m[3] * y + m[5];
		if (b->texCoords) {
			v.tex_coord.x = b->texCoords[i * 2];
			v.tex_coord.y = b->texCoords[i * 2 + 1];
		} else {
			v.tex_coord.x = v.tex_coord.y = 0.0f;
		}
		if (b->colors) {
			uint8_t c[4];
			std::memcpy(c, &b->colors[i], 4);   // メモリ上 R,G,B,A
			v.color = SDL_FColor{c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, c[3] / 255.0f * opacity};
		} else {
			v.color = SDL_FColor{1.0f, 1.0f, 1.0f, opacity};
		}
	}

	SDL_Rect savedClip{};
	const bool hadClip = SDL_RenderClipEnabled(g.ren);
	if (hadClip) SDL_GetRenderClipRect(g.ren, &savedClip);

	const uint8_t* itemBytes = reinterpret_cast<const uint8_t*>(b->items);
	for (uint32_t i = 0; i < b->itemCount; ++i) {
		const auto* it = reinterpret_cast<const kzgpu_mesh2d_item*>(itemBytes + static_cast<size_t>(i) * b->itemSize);
		if (it->type != KZGPU_MESH2D_ITEM_DRAW || it->indexCount == 0) continue;
		if (it->firstIndex + it->indexCount > b->indexCount) continue;
		if (it->stencil != KZGPU_MESH2D_STENCIL_NONE) continue;   // マスクは扱わない
		if ((it->filter != KZGPU_MESH2D_FILTER_NONE || it->post != KZGPU_MESH2D_POST_NONE ||
			 (it->flags & KZGPU_MESH2D_FLAG_TRIANGLE_STRIP)) && !g.warned) {
			g.warned = true;
			SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "sdl_mesh2d: color filters / post effects / strips are ignored");
		}
		g.indices.resize(it->indexCount);
		for (uint32_t k = 0; k < it->indexCount; ++k) {
			g.indices[k] = static_cast<int>(b->indices[it->firstIndex + k]) + it->baseVertex;
		}
		if (it->colorScale > 0.0f && it->colorScale != 1.0f) {
			// 頂点色の倍率（PocketGpu は 1 で渡す。違うときだけ掛ける）
			for (int idx : g.indices) {
				SDL_Vertex& v = g.verts[static_cast<size_t>(idx)];
				v.color.r = std::min(1.0f, v.color.r * it->colorScale);
				v.color.g = std::min(1.0f, v.color.g * it->colorScale);
				v.color.b = std::min(1.0f, v.color.b * it->colorScale);
			}
		}
		if (it->flags & KZGPU_MESH2D_FLAG_CLIP) {
			// 切り抜きはメッシュの座標。行列を掛けた外接矩形にする
			float xs[4], ys[4];
			const float cx[4] = {it->clip[0], it->clip[2], it->clip[0], it->clip[2]};
			const float cy[4] = {it->clip[1], it->clip[1], it->clip[3], it->clip[3]};
			for (int k = 0; k < 4; ++k) {
				xs[k] = m[0] * cx[k] + m[2] * cy[k] + m[4];
				ys[k] = m[1] * cx[k] + m[3] * cy[k] + m[5];
			}
			const int x0 = (int)std::floor(*std::min_element(xs, xs + 4));
			const int y0 = (int)std::floor(*std::min_element(ys, ys + 4));
			const int x1 = (int)std::ceil(*std::max_element(xs, xs + 4));
			const int y1 = (int)std::ceil(*std::max_element(ys, ys + 4));
			SDL_Rect r{x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
			if (hadClip) {
				SDL_Rect both{};
				if (!SDL_GetRectIntersection(&r, &savedClip, &both)) continue;
				r = both;
			}
			if (r.w <= 0 || r.h <= 0) continue;
			SDL_SetRenderClipRect(g.ren, &r);
		} else {
			SDL_SetRenderClipRect(g.ren, hadClip ? &savedClip : nullptr);
		}
		auto* t = static_cast<Tex*>(it->texture);
		const SDL_BlendMode mode = blendFor(it->blend);
		if (t) SDL_SetTextureBlendMode(t->tex, mode);
		else SDL_SetRenderDrawBlendMode(g.ren, mode);
		SDL_RenderGeometry(g.ren, t ? t->tex : nullptr, g.verts.data(), static_cast<int>(g.verts.size()),
						   g.indices.data(), static_cast<int>(g.indices.size()));
	}
	SDL_SetRenderClipRect(g.ren, hadClip ? &savedClip : nullptr);
	return 1;
}

} // namespace

const kzgpu_host_api* sdlMesh2DApi(SDL_Renderer* renderer) {
	g.ren = renderer;
	g.api = kzgpu_host_api{};
	g.api.size = sizeof(kzgpu_host_api);
	g.api.version = KZGPU_HOST_API_VERSION;
	g.api.getDevice = &getDevice;
	g.api.getShaderFormats = &getShaderFormats;
	g.api.getCurrentTarget = &getCurrentTarget;
	g.api.beginExternal = &beginExternal;
	g.api.endExternal = &endExternal;
	g.api.createMesh2DTexture = &createTexture;
	g.api.updateMesh2DTexture = &updateTexture;
	g.api.releaseMesh2DTexture = &releaseTexture;
	g.api.drawMesh2D = &drawMesh;
	g.api.log = &logMessage;
	return &g.api;
}

} // namespace kzpocket::sdl
