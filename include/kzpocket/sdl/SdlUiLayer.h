// kzpocket_sdl: PocketJS の UI（.pkb）を SDL_Renderer の上で動かす層
//
// 論理画面はホスト契約の最大の大きさ (host/pocket.host.json) で、UI の根の箱を窓の大きさにする (state で渡す。
// 単位は窓のポイント)。背景は塗らない (透過) ので、アプリが描いた本文の上に重ねて描く。
// アプリ → UI は状態を丸ごと ({"type":"state","value":…} の 1 行)、UI → アプリは JSON 1 行の操作。
// JSON の組み立て・解釈はアプリが持つ (ここは文字列のまま受け渡す。JSON ライブラリに依存しない)
#pragma once

#include "../PocketView.h"

#include <SDL3/SDL.h>
#include <memory>
#include <string>
#include <vector>

namespace kzpocket {
class GlyphwareTextSource;
}

namespace kzpocket::sdl {

class SdlUiLayer {
public:
	/// profile: アプリの pocket_profile.h から KZPOCKET_PROFILE で作ったもの。pkb: UI のパッケージのパス。
	/// fonts: UI の文字のフォント (先頭が主、残りはフォールバック。開けないものは飛ばす。1 つも開けなければ投げる)
	SdlUiLayer(SDL_Renderer *renderer, const Profile &profile, const std::string &pkb,
	           const std::vector<std::string> &fonts);
	/// UI のパッケージをメモリから渡す (実行ファイルに埋め込んだときなど)
	SdlUiLayer(SDL_Renderer *renderer, const Profile &profile, std::vector<uint8_t> package,
	           const std::vector<std::string> &fonts);
	~SdlUiLayer();
	SdlUiLayer(const SdlUiLayer &) = delete;
	SdlUiLayer &operator=(const SdlUiLayer &) = delete;

	/// 状態を送る。valueJson は状態そのもの (オブジェクトの JSON)。前に送ったものと同じなら送らない。送ったら true
	bool SetState(const std::string &valueJson);

	/// マウス (窓のポイント)。押していなくても毎フレーム渡す。UI の外に出たら x = y = -1
	void SetPointer(float x, float y, bool down);
	/// ホイール (ポイント。y が正で内容の終わり側へ)
	void AddScroll(float dx, float dy);

	/// 1 フレーム進める (1/60 秒)。失敗したら false (状態はログへ)。描き直しが要るかは返さない
	bool Tick();
	/// 今の描画先へ scale 倍 (窓の画素密度) で描く
	void Draw(float scale);
	/// UI から届いた操作 (JSON 1 行)。無ければ false
	bool Receive(std::string &line);

	/// UI の文字と同じ測り方での 1 行の幅 (論理 px)。slot は PocketJS のフォントの番号 (1 = text-sm)
	float TextWidth(const std::string &utf8, uint32_t slot = 1) const;

	PocketView &View() { return *view_; }

private:
	std::unique_ptr<GlyphwareTextSource> text_;
	std::unique_ptr<PocketView> view_;
	std::string lastState_;
};

/// SDL のマウスホイール 1 目盛りを UI のスクロール量 (ポイント) にする係数 (両アプリで使ってきた値)
constexpr float kWheelPoints = 40.0f;

} // namespace kzpocket::sdl
