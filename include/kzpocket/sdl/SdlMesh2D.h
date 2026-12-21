// kzgpu の 2D メッシュの関数表を SDL_Renderer で実装する（PocketGpu が UI を描くのに使う。kzpocket_sdl）
//
// PocketGpu が使うのはテクスチャの作成・更新・解放と drawMesh2D の 4 つで、合成は通常の α（BLEND_ALPHA）と
// 矩形の切り抜きだけ。SDL_Renderer は各 OS の描画 API（D3D11/12・Metal・Vulkan・OpenGL・ソフトウェア）で動くので、
// kzgpu 本体（SDL_GPU）は要らない。ステンシル・色フィルタ・後処理は無視する（jsengine の gles_mesh2d と同じ扱い）
#pragma once

#include <SDL3/SDL.h>
#include <kzgpu_host_api.h>

namespace kzpocket::sdl {

/// renderer へ描く関数表を返す（renderer は表を使う間生きていること。メインスレッドからだけ呼ぶ）
const kzgpu_host_api* sdlMesh2DApi(SDL_Renderer* renderer);

} // namespace kzpocket::sdl
