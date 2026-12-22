// kzpocket: PocketJS の UI を動かす共通部 (ランタイムの組み立て・CPU 版の描画・入力・サービス)
#include "kzpocket/PocketView.h"
#include "kzpocket/PocketGpu.h"
#include "kzpocket/pocket_text_provider.h"

#include <pocket/pocket_guest_quickjs.h>
#include <pocket/drivers.h>
#include <pocket/spec.h>

#include <cstring>
#include <stdexcept>

namespace kzpocket {

// ---------------------------------------------------------------------------
// ログ

static LogFunc g_log = nullptr;
void SetLogFunc(LogFunc func) { g_log = func; }
void Log(int level, const char *message) { if (g_log) g_log(level, message); }

void SlotStyle(uint32_t slot, int &px, bool &bold) {
	static const int sizes[7] = { 12, 14, 16, 18, 20, 24, 36 };
	bold = false;
	if (slot < 7) px = sizes[slot];
	else if (slot < 14) { px = sizes[slot - 7]; bold = true; }
	else if (slot == 14 || slot == 15) { px = 54; bold = slot == 15; }
	else if (slot >= 16 && slot <= 18) px = sizes[slot - 16];
	else if (slot == 19 || slot == 20) { px = 10; bold = slot == 20; }
	else px = 16;
}

// service op のコード (contracts/spec/ui-ops.ts)
static const uint16_t OP_SVC_OPEN = 30;
static const uint16_t OP_SVC_POLL = 31;
static const uint16_t OP_SVC_SEND = 32;

static inline void BlendPixel(uint8_t *d, uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
	if (!a) return;
	uint32_t ia = 255 - a;
	d[0] = (uint8_t)((r * a + d[0] * ia + 127) / 255);
	d[1] = (uint8_t)((g * a + d[1] * ia + 127) / 255);
	d[2] = (uint8_t)((b * a + d[2] * ia + 127) / 255);
	d[3] = (uint8_t)(a + (d[3] * ia + 127) / 255);
}

[[noreturn]] static void Fail(const char *what, int32_t status, const std::string &why = {}) {
	throw std::runtime_error(std::string("PocketView: ") + what + " failed status=" + std::to_string(status) + why);
}

// JS の例外の文 (": RangeError: …")。JS の失敗でなければ空
static std::string GuestError(const pocket_guest_quickjs *guest) {
	const char *e = guest ? pocket_guest_quickjs_error(guest) : nullptr;
	return e && *e ? std::string(": ") + e : std::string();
}

// ---------------------------------------------------------------------------
// PocketJS のランタイムへ渡す C の口。Rust コアから呼ばれるので、どれも例外を外へ出さない

struct PocketView::Callbacks {
	// ---- package source (メモリ上の .pkb 全体)
	static int32_t PkgLength(void *self, size_t *out) { *out = ((PocketView *)self)->package.size(); return POCKET_STATUS_OK; }
	static int32_t PkgAll(void *self, const uint8_t **out, size_t *length) {
		PocketView *v = (PocketView *)self; *out = v->package.data(); *length = v->package.size(); return POCKET_STATUS_OK;
	}
	static int32_t PkgRange(void *self, size_t offset, uint8_t *out, size_t capacity, size_t *read) {
		PocketView *v = (PocketView *)self;
		if (offset > v->package.size()) return POCKET_STATUS_INVALID;
		size_t remaining = v->package.size() - offset;
		*read = remaining < capacity ? remaining : capacity;
		if (*read) memcpy(out, v->package.data() + offset, *read);
		return POCKET_STATUS_OK;
	}

	// ---- display (CPU から見えるバッファ 1 枚)
	static int32_t Descriptor(void *self, pocket_display_descriptor *out) {
		PocketView *v = (PocketView *)self;
		memset(out, 0, sizeof(*out));
		out->struct_size = sizeof(*out);
		out->role = POCKET_DISPLAY_ROLE_PRIMARY;
		out->width = v->width; out->height = v->height;
		out->pixel_format = POCKET_PIXEL_FORMAT_RGBA8888;
		out->stride_bytes = (size_t)v->width * 4;
		out->target_kind = POCKET_TARGET_CPU_VISIBLE;
		out->flags = POCKET_DISPLAY_FRAME_STORAGE | POCKET_DISPLAY_PARTIAL_REFRESH;
		out->refresh_width = out->refresh_height = out->window_x_alignment = out->window_y_alignment = 1;
		return POCKET_STATUS_OK;
	}
	static int32_t Acquire(void *self, const pocket_rect *requested, pocket_target *out) {
		PocketView *v = (PocketView *)self;
		v->region = *requested;
		v->surface = pocket_surface{ sizeof(pocket_surface), v->pixels.data(), v->pixels.size(), &v->region, (size_t)v->width * 4, POCKET_PIXEL_FORMAT_RGBA8888 };
		*out = pocket_target{ sizeof(pocket_target), POCKET_TARGET_CPU_VISIBLE, &v->region, POCKET_PIXEL_FORMAT_RGBA8888, &v->surface, 0 };
		return POCKET_STATUS_OK;
	}
	static int32_t Flush(void *self, const pocket_rect *regions, size_t count, uint64_t *token) {
		PocketView *v = (PocketView *)self;
		if (v->flush) {
			try {
				for (size_t i = 0; i < count; i++) {
					// 画面の外は切る
					int x0 = (int)regions[i].x, y0 = (int)regions[i].y;
					int x1 = x0 + (int)regions[i].width, y1 = y0 + (int)regions[i].height;
					if (x0 < 0) x0 = 0;
					if (y0 < 0) y0 = 0;
					if (x1 > (int)v->width) x1 = (int)v->width;
					if (y1 > (int)v->height) y1 = (int)v->height;
					if (x0 >= x1 || y0 >= y1) continue;
					v->flush(x0, y0, x1 - x0, y1 - y0, v->pixels.data(), (size_t)v->width * 4);
				}
			} catch (...) {
				return POCKET_STATUS_FAILED;
			}
		}
		*token = ++v->flushToken;
		return POCKET_STATUS_OK;
	}
	static int32_t WaitDisplay(void *, uint64_t) { return POCKET_STATUS_OK; }

	// ---- 文字の計測・折り返し (core のレイアウトから呼ばれる)
	static int32_t TextMeasure(void *self, const uint8_t *utf8, size_t length, uint32_t slot, float tracking, float lineHeight, float *out) {
		try {
			((PocketView *)self)->text->Measure(std::string((const char *)utf8, length), slot, tracking, lineHeight, out[0], out[1]);
		} catch (...) {
			return POCKET_STATUS_FAILED;
		}
		return POCKET_STATUS_OK;
	}
	static int32_t TextWrap(void *self, const uint8_t *utf8, size_t length, uint32_t slot, float maxWidth, uint32_t *breaks, size_t capacity, size_t *count) {
		std::vector<uint32_t> list;
		try {
			((PocketView *)self)->text->Wrap(std::string((const char *)utf8, length), slot, maxWidth, list);
		} catch (...) {
			return POCKET_STATUS_FAILED;
		}
		*count = list.size();
		if (list.size() <= capacity && !list.empty()) memcpy(breaks, list.data(), list.size() * sizeof(uint32_t));
		return POCKET_STATUS_OK;
	}

	// ---- レンダラー: 取得領域を消して DrawList を頭から描く。TEXT_RUN 系だけ自前、他は SDK のラスタ
	static int32_t RendererDescriptor(void *, pocket_renderer_descriptor *out) {
		static const uint32_t formats[] = { POCKET_PIXEL_FORMAT_RGBA8888 };
		memset(out, 0, sizeof(*out));
		out->struct_size = sizeof(*out);
		out->pixel_formats = formats;
		out->pixel_format_count = 1;
		out->target_kind = POCKET_TARGET_CPU_VISIBLE;
		out->synchronization = POCKET_SYNC_IMMEDIATE;
		out->draw_list_version = POCKET_DRAW_LIST_VERSION;
		out->zero_copy = 0;
		return POCKET_STATUS_OK;
	}
	// damage 矩形 1 つ分の再生。clip はその矩形 (物理 px)。各命令の clip をこれで絞ってから描く
	struct VisitContext { PocketView *view; pocket_surface *surface; const pocket_render_resources *resources; int clip[4]; };
	static int32_t VisitOp(void *context, const pocket_draw_op *op) {
		VisitContext *vc = (VisitContext *)context;
		int scale = (int)(op->scale ? op->scale : 1);
		int clip[4] = { op->clip->x0 * scale, op->clip->y0 * scale, op->clip->x1 * scale, op->clip->y1 * scale };
		for (int k = 0; k < 2; k++) if (clip[k] < vc->clip[k]) clip[k] = vc->clip[k];
		for (int k = 2; k < 4; k++) if (clip[k] > vc->clip[k]) clip[k] = vc->clip[k];
		if (clip[0] >= clip[2] || clip[1] >= clip[3]) return POCKET_STATUS_OK;
		uint32_t code = op->words[0];
		if (code == POCKET_DRAW_OP_TEXT_RUN || code == POCKET_DRAW_OP_TEXT_RUN_XF) {
			try {
				vc->view->PaintText(op, vc->surface->pixels, vc->surface->stride_bytes, clip);
			} catch (...) {
				return POCKET_STATUS_FAILED;
			}
			return POCKET_STATUS_OK;
		}
		pocket_logical_clip narrowed{ sizeof(pocket_logical_clip), clip[0] / scale, clip[1] / scale, clip[2] / scale, clip[3] / scale };
		pocket_draw_op local = *op;
		local.clip = &narrowed;
		return pocket_raster_draw_op(vc->surface, &local, vc->resources);
	}
	static int32_t Render(void *self, const pocket_frame_input *frame, uint64_t *submission) {
		PocketView *v = (PocketView *)self;
		*submission = 0;
		// GPU 版の描画部へ命令を写す (描くのは DrawGpu)。失敗したら GPU 版を止める
		if (v->gpu) {
			try {
				v->gpu->Record(frame);
			} catch (...) {
				Log(1, "kzpocket: GPU recording failed; GPU drawing disabled");
				v->gpu.reset();
			}
		}
		if (!v->flush) return POCKET_STATUS_OK;
		if (frame->target->kind != POCKET_TARGET_CPU_VISIBLE || !frame->target->surface) return POCKET_STATUS_UNSUPPORTED;
		pocket_surface *surface = frame->target->surface;
		const pocket_rect *r = frame->target->region;
		// damage が空なら取得領域全体を描く (SDK のソフトウェアラスタと同じ扱い)
		size_t count = frame->damage_count ? frame->damage_count : 1;
		for (size_t i = 0; i < count; i++) {
			const pocket_rect &d = frame->damage_count ? frame->damage[i] : *r;
			VisitContext vc{ v, surface, frame->resources,
				{ (int)d.x, (int)d.y, (int)(d.x + d.width), (int)(d.y + d.height) } };
			if (vc.clip[0] < (int)r->x) vc.clip[0] = (int)r->x;
			if (vc.clip[1] < (int)r->y) vc.clip[1] = (int)r->y;
			if (vc.clip[2] > (int)(r->x + r->width)) vc.clip[2] = (int)(r->x + r->width);
			if (vc.clip[3] > (int)(r->y + r->height)) vc.clip[3] = (int)(r->y + r->height);
			if (vc.clip[0] >= vc.clip[2] || vc.clip[1] >= vc.clip[3]) continue;
			int32_t s = RenderRect(v, frame, surface, vc, 0);
			if (s != POCKET_STATUS_OK) return s;
			if (v->transparent) {
				// 白の背景にもう 1 回描き、黒の背景の結果との差からアルファを求める。
				// 重ねる処理 (dst × (1 − a) + src × a) は背景について一次式なので、
				// 黒の背景の結果 = 前乗算の色、白 − 黒 = 255 × (1 − 全体の a) になる
				if (v->pixelsWhite.size() != v->pixels.size()) v->pixelsWhite.assign(v->pixels.size(), 0);
				v->surfaceWhite = *surface;
				v->surfaceWhite.pixels = v->pixelsWhite.data();
				VisitContext vw = vc;
				vw.surface = &v->surfaceWhite;
				if ((s = RenderRect(v, frame, &v->surfaceWhite, vw, 255)) != POCKET_STATUS_OK) return s;
				for (int y = vc.clip[1]; y < vc.clip[3]; y++) {
					size_t off = (size_t)y * surface->stride_bytes + (size_t)vc.clip[0] * 4;
					uint8_t *b = surface->pixels + off;
					const uint8_t *w = v->pixelsWhite.data() + off;
					for (int x = vc.clip[0]; x < vc.clip[2]; x++, b += 4, w += 4) {
						int diff = ((int)w[0] - b[0]) + ((int)w[1] - b[1]) + ((int)w[2] - b[2]);
						int a = 255 - (diff + 1) / 3;
						if (a < 0) a = 0; else if (a > 255) a = 255;
						for (int k = 0; k < 3; k++) if (b[k] > a) b[k] = (uint8_t)a;
						b[3] = (uint8_t)a;
					}
				}
			}
		}
		return POCKET_STATUS_OK;
	}
	// damage 矩形 1 つを背景色 bg (0 = 黒 / 255 = 白、アルファは不透明) で塗ってから命令列を再生する
	static int32_t RenderRect(PocketView *v, const pocket_frame_input *frame, pocket_surface *surface, VisitContext &vc, uint8_t bg) {
		for (int y = vc.clip[1]; y < vc.clip[3]; y++) {
			uint8_t *row = surface->pixels + (size_t)y * surface->stride_bytes + (size_t)vc.clip[0] * 4;
			for (int x = vc.clip[0]; x < vc.clip[2]; x++, row += 4) { row[0] = row[1] = row[2] = bg; row[3] = 255; }
		}
		(void)v;
		return pocket_draw_list_visit(frame->list, frame->resources, 1, &Callbacks::VisitOp, &vc);
	}
	static int32_t RenderWait(void *, uint64_t) { return POCKET_STATUS_OK; }
	static void RenderRetire(void *, uint64_t) {}

	// ---- input source
	static uint32_t InputClasses(void *) { return POCKET_INPUT_CLASS_BUTTONS | POCKET_INPUT_CLASS_POINTER; }
	static int32_t InputPoll(void *self, pocket_input_frame_builder *builder) {
		PocketView *v = (PocketView *)self;
		pocket_pointer pointer{};
		pointer.struct_size = sizeof(pointer);
		pointer.surface = 0;
		pointer.x = v->pointerX; pointer.y = v->pointerY;
		pointer.buttons = v->pointerDown ? 1u : 0u;
		pocket_input_frame frame{};
		frame.struct_size = sizeof(frame);
		frame.buttons = v->buttons;
		frame.pointer = v->pointerValid ? &pointer : nullptr;
		// スクロールはポインタと一緒に届く (ポインタの無いフレームでは捨てられる)
		frame.scroll[0] = v->scrollX; frame.scroll[1] = v->scrollY;
		v->scrollX = v->scrollY = 0;
		return builder->append(builder->context, &frame);
	}

	// ---- service op (エンジンとの JSON 1 行チャネル)
	static int32_t Dispatch(void *self, uint16_t op, const pocket_op_arg *args, size_t argc, pocket_result *out) {
		PocketView *v = (PocketView *)self;
		memset(out, 0, sizeof(*out));
		out->struct_size = sizeof(*out);
		try {
			switch (op) {
			case OP_SVC_OPEN: {
				std::string name = argc > 0 && args[0].tag == POCKET_ARG_BYTES ? std::string((const char *)args[0].bytes, args[0].byte_length) : std::string();
				v->serviceOpen = (name == "pocket.overlay");
				out->tag = POCKET_RESULT_I64; out->integer = v->serviceOpen ? 1 : 0;
				return POCKET_STATUS_OK;
			}
			case OP_SVC_POLL:
				if (!v->serviceOpen || v->inbox.empty()) { out->tag = POCKET_RESULT_NONE; return POCKET_STATUS_OK; }
				v->pollResult.clear();
				while (!v->inbox.empty()) { v->pollResult += v->inbox.front(); v->pollResult += '\n'; v->inbox.pop_front(); }
				out->tag = POCKET_RESULT_BYTES;
				out->bytes = (const uint8_t *)v->pollResult.data();
				out->byte_length = v->pollResult.size();
				return POCKET_STATUS_OK;
			case OP_SVC_SEND:
				if (argc > 0 && args[0].tag == POCKET_ARG_BYTES) v->outbox.emplace_back((const char *)args[0].bytes, args[0].byte_length);
				out->tag = POCKET_RESULT_NONE;
				return POCKET_STATUS_OK;
			}
		} catch (...) {
			return POCKET_STATUS_FAILED;
		}
		return POCKET_STATUS_UNSUPPORTED;
	}
};

// ---------------------------------------------------------------------------

PocketView::PocketView(const Profile &p, TextSource *t, std::vector<uint8_t> pkg, FlushFunc f, const kzgpu_host_api *gpuApi)
	: profile(p), text(t), package(std::move(pkg)), flush(std::move(f)), width(p.width), height(p.height) {
	if (!text) throw std::runtime_error("PocketView: text source required");
	if (!profile.facts || !profile.hash || !width || !height) throw std::runtime_error("PocketView: invalid profile");
	if (!flush && !gpuApi) throw std::runtime_error("PocketView: neither CPU output nor GPU given");
	if (gpuApi && !EnableGpu(gpuApi)) throw std::runtime_error("PocketView: GPU not usable");
	pixels.assign((size_t)width * height * 4, 0);
	try {
		Boot();
	} catch (...) {
		if (runtime) pocket_runtime_destroy(runtime);
		if (guest) pocket_guest_quickjs_destroy(guest);
		runtime = nullptr; guest = nullptr;
		throw;
	}
}

PocketView::~PocketView() {
	if (runtime) pocket_runtime_destroy(runtime);
	if (guest) pocket_guest_quickjs_destroy(guest);
	gpu.reset();
}

void PocketView::SetPointer(float x, float y, bool down) {
	pointerX = x; pointerY = y; pointerDown = down; pointerValid = true;
}

void PocketView::Post(const std::string &line) { inbox.push_back(line); }

bool PocketView::Receive(std::string &line) {
	if (outbox.empty()) return false;
	line = std::move(outbox.front());
	outbox.pop_front();
	return true;
}

bool PocketView::Tick() {
	if (!runtime) return false;
	int32_t status = pocket_runtime_tick(runtime);
	if (status != POCKET_STATUS_OK) {
		Log(1, ("kzpocket: tick failed status=" + std::to_string(status) + GuestError(guest)).c_str());
		return false;
	}
	return true;
}

bool PocketView::UpdateTexture(int32_t handle, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *pixels,
	size_t length) {
	if (!runtime || handle < 0 || !pixels) return false;
	return pocket_runtime_update_texture(runtime, handle, x, y, w, h, pixels, length) == POCKET_STATUS_OK;
}

bool PocketView::GpuUsable(const kzgpu_host_api *api) { return PocketGpu::Usable(api); }

bool PocketView::EnableGpu(const kzgpu_host_api *api) {
	if (gpu) return true;
	if (!PocketGpu::Usable(api)) return false;
	gpu.reset(new PocketGpu(api, text));
	gpu->SetTransparent(transparent);
	return true;
}

void PocketView::DisableGpu() { gpu.reset(); }

void PocketView::SetTransparent(bool on) {
	transparent = on;
	if (gpu) gpu->SetTransparent(on);
}

bool PocketView::DrawGpu(float x, float y, float scale) {
	if (!gpu) return false;
	return gpu->Draw(x, y, scale, width, height);
}

// TEXT_RUN / TEXT_RUN_XF を RGBA8888 の面へ描く (TEXT_RUN_XF の変形は無視)。clip は物理 px の矩形 [x0,y0,x1,y1)
void PocketView::PaintText(const pocket_draw_op *op, uint8_t *surfacePixels, size_t stride, const int clip[4]) {
	uint32_t color;
	if (!text->LayoutGlyphs(op, (float)(op->scale ? op->scale : 1), glyphs, color)) return;
	uint32_t cr = color & 0xff, cg = (color >> 8) & 0xff, cb = (color >> 16) & 0xff, ca = color >> 24;
	for (const TextSource::Glyph &g : glyphs) {
		int bpp = g.color ? 4 : 1;
		for (int r = 0; r < g.height; r++) {
			int y = g.y + r;
			if (y < clip[1] || y >= clip[3]) continue;
			const uint8_t *src = g.pixels + (size_t)r * g.width * bpp;
			uint8_t *row = surfacePixels + (size_t)y * stride;
			for (int c = 0; c < g.width; c++) {
				int x = g.x + c;
				if (x < clip[0] || x >= clip[2]) continue;
				uint8_t *d = row + (size_t)x * 4;
				if (g.color) {
					// カラー絵文字 (前乗算 BGRA)。文字色のアルファだけ掛ける
					const uint8_t *s = src + c * 4;
					uint32_t a = s[3] * ca / 255;
					if (!a) continue;
					uint32_t ia = 255 - a;
					d[0] = (uint8_t)((s[2] * ca / 255) + (d[0] * ia + 127) / 255);
					d[1] = (uint8_t)((s[1] * ca / 255) + (d[1] * ia + 127) / 255);
					d[2] = (uint8_t)((s[0] * ca / 255) + (d[2] * ia + 127) / 255);
					d[3] = (uint8_t)(a + (d[3] * ia + 127) / 255);
				} else {
					BlendPixel(d, cr, cg, cb, src[c] * ca / 255);
				}
			}
		}
	}
}

void PocketView::Boot() {
	pocket_runtime_config config{};
	config.struct_size = sizeof(config);
	memcpy(config.profile_hash, profile.hash, sizeof(config.profile_hash));
	config.host_abi = POCKET_BINDING_GENERATION;
	config.tick_hz = profile.tickHz;
	config.heap_limit = 64u * 1024 * 1024;
	config.frame_buffer_budget = (size_t)width * height * 4;
	config.profile = profile.facts;
	runtime = pocket_runtime_create(&config);
	if (!runtime) throw std::runtime_error("PocketView: pocket_runtime_create failed");

	guest = pocket_guest_quickjs_create(POCKET_QJS_CANONICAL);
	if (!guest) throw std::runtime_error("PocketView: guest create failed");
	int32_t s;
	if ((s = pocket_runtime_set_guest(runtime, pocket_guest_quickjs_vtable(), guest)) != POCKET_STATUS_OK) Fail("set_guest", s);

	static const pocket_op_provider_v1 provider = { sizeof(pocket_op_provider_v1), &Callbacks::Dispatch };
	static const uint16_t ops[] = { OP_SVC_OPEN, OP_SVC_POLL, OP_SVC_SEND };
	if ((s = pocket_runtime_add_op_provider(runtime, &provider, this, ops, 3)) != POCKET_STATUS_OK) Fail("add_op_provider", s);

	static const pocket_package_source_v1 source = { sizeof(pocket_package_source_v1), &Callbacks::PkgLength, &Callbacks::PkgAll, &Callbacks::PkgRange, nullptr, nullptr };
	if ((s = pocket_runtime_set_package_source(runtime, &source, this)) != POCKET_STATUS_OK) Fail("set_package_source", s);

	static const pocket_text_provider_v1 textProvider = { sizeof(pocket_text_provider_v1), &Callbacks::TextMeasure, &Callbacks::TextWrap };
	if ((s = pocket_runtime_set_text_provider(runtime, &textProvider, this)) != POCKET_STATUS_OK) Fail("set_text_provider", s);

	static const pocket_renderer_v1 renderer = { sizeof(pocket_renderer_v1), &Callbacks::RendererDescriptor, &Callbacks::Render,
		&Callbacks::RenderWait, &Callbacks::RenderRetire, nullptr };
	pocket_renderer_id rendererId = pocket_runtime_add_renderer(runtime, &renderer, this);

	static pocket_display_output_v1 display = [] {
		pocket_display_output_v1 d{};
		d.struct_size = sizeof(d);
		d.descriptor = &Callbacks::Descriptor;
		d.acquire = &Callbacks::Acquire;
		d.flush = &Callbacks::Flush;
		d.wait = &Callbacks::WaitDisplay;
		return d;
	}();
	if ((s = pocket_runtime_add_display(runtime, &display, this, rendererId)) != POCKET_STATUS_OK) Fail("add_display", s);

	static const pocket_input_source_v1 input = { sizeof(pocket_input_source_v1), &Callbacks::InputClasses, &Callbacks::InputPoll };
	if ((s = pocket_runtime_add_input_source(runtime, &input, this)) != POCKET_STATUS_OK) Fail("add_input_source", s);

	if ((s = pocket_runtime_boot(runtime)) != POCKET_STATUS_OK) Fail("boot", s, GuestError(guest));
}

} // namespace kzpocket
