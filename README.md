# kzpocket

[PocketJS](https://github.com/pocket-nexus/pocketjs) (TSX/Solid + Tailwind 風クラスで書いた UI を QuickJS + Rust コアで
動かす UI ランタイム) を、**エンジンに依らず**組み込むための共通部。吉里吉里Z (krkrpocket プラグイン) と、ほかの SDL_GPU 系エンジンで共用する。

**デスクトップアプリを作るとき**は [docs/アプリの作り方.md](docs/アプリの作り方.md) (手引き) と [examples/desktop](examples/desktop) (そのまま動く見本) から始める。

**状態: 研究用。** PocketJS は ABI がまだ固まっておらず、文字計測の口 (`pocket_runtime_set_text_provider`) を足した fork が要る。

## 何をするか / エンジンが何をするか

`kzpocket::PocketView` 1 つが PocketJS のランタイム 1 つ (= UI 1 画面) を持つ。

| kzpocket が持つ | エンジンが持つ |
|---|---|
| ランタイムの組み立て (ゲスト・パッケージ・表示・レンダラー・入力・サービス) | `.pkb` を読んでバイト列で渡す |
| PocketJS のホストフック 6 個 (メモリ確保・ログ・パニック) | ログの出し先 (`kzpocket::SetLogFunc`) |
| CPU 版: SDK のソフトウェアラスタ + 文字の合成 (RGBA8888 の画面 1 枚) | flush で届く矩形を自分の画面 (レイヤ・テクスチャ) へ写す |
| GPU 版: DrawList を kzgpu の 2D メッシュ描画で描く (`PocketGpu`) | kzgpu の関数表 (`kzgpu_host_api`) を渡し、描画中に `DrawGpu` を呼ぶ |
| 文字の計測・折り返し・描画の呼び出し | 文字の口 `kzpocket::TextSource` の実装 (シェイピング・ラスタライズ) |
| "pocket.overlay" サービス (JSON 1 行のチャネル) | `Post` / `Receive` でやり取りし、毎フレーム `SetPointer` / `SetButtons` → `Tick` |
| QuickJS-NG 0.16.2 の同梱 (`external/quickjs-ng`、MIT) | |

```cpp
#include <kzpocket/PocketView.h>
#include "pocket_profile.h"   // `pocket host export` で出したホスト契約 (エンジンごと)

kzpocket::SetLogFunc(myLog);
MyText text;                  // kzpocket::TextSource を実装したもの
kzpocket::PocketView view(KZPOCKET_PROFILE(pocket_profile), &text, loadFile("hello.pkb"),
    [](int x, int y, int w, int h, const uint8_t *rgba, size_t stride) { /* 画面へ写す */ },
    gpuApi /* kzgpu_host_api*。CPU 版だけなら nullptr */);
// 毎フレーム
view.SetPointer(x, y, down);  // マウス (論理 px、押していなくても毎フレーム)。押下はタッチと同じ扱い
view.AddScroll(dx, dy);       // ホイール (論理 px、dy が正で下へ)。次の Tick までの分を足し込む
view.SetButtons(POCKET_BUTTON_CIRCLE);
view.Tick();
view.DrawGpu(0, 0, 2.0f);     // GPU 版: ホストの描画中に、今の描画先へ 2 倍で
std::string line;
while (view.Receive(line)) { /* UI から届いた JSON */ }
```

- マウスを使うときはホスト契約の capabilities とアプリの features に `input.pointer` (ホイールは `input.scroll` も) を入れる。
  `input.cursor` はアナログスティックで動かす仮想カーソルで、マウスとは別
- flush を空にすると CPU のラスタを動かさない (GPU 版だけ。どちらも無ければ投げる)
- 透過 (ゲーム画面などに重ねる): 最初の `Tick` より前に `SetTransparent(true)`。背景を塗らず、CPU 版の flush の画素は前乗算アルファ
  (重ねるときは dst × (1 − a) + src)、GPU 版は描画先へそのまま重ねる。CPU 版は damage 矩形を黒と白の背景に 1 回ずつ描いて
  差からアルファを求める (PocketJS のソフトウェアラスタは書き込み先を不透明として扱うため。PocketJS 本体の変更は要らない)。
  ラスタの手間はおよそ 2 倍
- 失敗は `std::runtime_error`。Rust コアから呼ばれる口では例外を外へ出さない (`TextSource` の実装は投げてよい)
- `TextSource::LayoutGlyphs` は CPU 版・GPU 版の両方が使う (グリフ画像の配置。カバレッジ 1 byte/px か、α 掛け済み BGRA)
- GPU 版の詳細 (命令の対応、文字のアトラス、統計 `lastItems` など) は `include/kzpocket/PocketGpu.h`
- GPU 版が表から使うのは `createMesh2DTexture` / `updateMesh2DTexture` / `releaseMesh2DTexture` / `drawMesh2D` だけで、
  描き方は α 合成 (`KZGPU_MESH2D_BLEND_ALPHA`) と矩形クリップだけ。SDL_GPU のデバイス (`getDevice`) は要らないので、
  OpenGL ES などでこの 4 つだけを実装した表でも描ける

## 構成

| 場所 | 中身 |
|---|---|
| `include/kzpocket/PocketView.h` / `src/PocketView.cpp` | 共通部の本体 |
| `include/kzpocket/TextSource.h` | 文字の口、フォントスロットの対応 (`SlotStyle`) |
| `include/kzpocket/ShapedTextSource.h` / `src/ShapedTextSource.cpp` | 文字の口の共通部: 計測・折り返し・禁則・グリフの配置とキャッシュ。エンジンは 1 行のシェイピング (`ShapeLine`) と 1 グリフの画像 (`RenderGlyph`) だけを書く。1 行の幅は `LineWidth` で測れる |
| `include/kzpocket/GlyphwareTextSource.h` / `src/GlyphwareTextSource.cpp` | glyphware でそのまま組む `ShapedTextSource` (別ターゲット `kzpocket_glyphware`) |
| `include/kzpocket/PocketGpu.h` / `src/PocketGpu.cpp` | GPU 版の描画部 (kzgpu の関数表だけを使う) |
| `include/kzpocket/dialog/` / `src/dialog/` / `dialog_ui/` | 定義から組み立てる入力画面 (別ターゲット `kzpocket_dialog`)。画面を重ねて出し、文字の編集や画面のキーボードも持つ。[docs/ダイアログの使い方.md](docs/ダイアログの使い方.md)。メニューのバーとポップアップ (`Menu.h`) も入る。[docs/メニューの使い方.md](docs/メニューの使い方.md) |
| `include/kzpocket/sdl/` / `src/sdl/` | SDL3 で作るデスクトップアプリの土台 (別ターゲット `kzpocket_sdl`)。下の表 |
| `docs/アプリの作り方.md` / `examples/desktop/` | `kzpocket_sdl` でアプリを作る手引きと、その見本 (kzpocket のビルドには入らない) |
| `include/kzpocket/Utf.h` | UTF-8 / UTF-16 の変換 |
| `include/kzpocket/pocket_text_provider.h` | PocketJS アーカイブに足した `pocket_runtime_set_text_provider` の宣言 |
| `src/HostHooks.cpp` | PocketJS のホストフック |
| `third_party/kzgpu/` | kzgpu の純 C ヘッダー (`kzgpu_host_api.h` / `kzgpu_mesh2d.h`) の写し。元が変わったら写し直す |
| `external/quickjs-ng/` | QuickJS-NG 0.16.2 (`cutils.h` に、`__FreeBSD__` を定義するが `malloc_np.h` を持たない環境向けの分岐を 1 か所追加) |

## ビルド

`add_subdirectory` で使い、`kzpocket` をリンクする (QuickJS-NG・PocketJS ゲスト・Rust アーカイブも付いてくる)。

| 変数 | 意味 |
|---|---|
| `KZPOCKET_SDK_DIR` | 手元にある PocketJS C SDK。渡せばいつもこれを使う (PocketJS の版か環境が違えば止める)。空なら次の変数で決まる |
| `KZPOCKET_SDK_SOURCE` | `AUTO` (既定) / `BUILD` / `PREBUILT`。下の「PocketJS の C SDK」 |
| `KZPOCKET_AUTO_SDK` | 既定 ON。OFF なら SDK を作らず取りもせず、すでにあるものが見つからないときはエラーにする |
| `POCKETJS_DIR` | SDK を作るときの PocketJS のソース。既定は同じ階層の `pocketjs`。無ければ GitHub から `KZPOCKET_POCKETJS_REV` の版を取る |
| `KZPOCKET_KZGPU_INCLUDE_DIR` | kzgpu の純 C ヘッダーの場所。空なら `third_party/kzgpu` |
| `KZPOCKET_QUICKJS_TARGET` | エンジンがすでに QuickJS-NG をリンクしていて二重定義になるとき、そのターゲット名 (版の違いに注意) |
| `KZPOCKET_GLYPHWARE_DIR` | glyphware の checkout。指定すると取り込んで `kzpocket_glyphware` を作る。すでに `glyphware` ターゲットがあればそれを使う |
| `KZPOCKET_BUILD_DIALOG` | 既定 OFF。`kzpocket_dialog` (入力画面とメニュー) を作る |
| `KZPOCKET_BUILD_SDL` | 既定 ON。`kzpocket_glyphware` と SDL3 (`SDL3::SDL3` か `find_package(SDL3)`) があれば `kzpocket_sdl` を作る |

### PocketJS の C SDK

`KZPOCKET_SDK_SOURCE` で、どこから用意するかを選ぶ:

| 値 | 動き |
|---|---|
| `AUTO` | 作成済みがあればそれを取り、無い環境や取れないときはソースから作る (bun と cargo (Rust) が要る)。下の作り方の変数を渡したとき、`POCKETJS_DIR` に求める版と違うか変更のあるソースがあるときも、ソースから作る |
| `BUILD` | 必ずソースから作る。作れなければ止める |
| `PREBUILT` | 必ず作成済みを取る。取れないか SHA-256 が合わなければ止める |

作成済みの一覧は `cmake/pocket_sdk_prebuilt.json` (場所は `KZPOCKET_SDK_PREBUILT_LIST` で変えられる)。
Windows (x64・x86・ARM64)、Linux (x64。glibc 2.31 で確認)、macOS (Apple シリコン・Intel) の分がある。
取るときに bun・Rust・PocketJS のツリーは要らない。Actions で作ったものなので、誰がビルドしても同じ中身になり、残るホームのパスも
Actions のものだけになる。

configure の最後の `kzpocket: PocketJS SDK:` の行に、使った SDK の場所・用意のしかた・PocketJS の版・環境・Rust の版が出る。

ソースから作ったものは共通の置き場に残り、ほかのビルドフォルダやアプリでも使い回す。置き場は `KZPOCKET_SDK_CACHE_DIR`
(CMake の変数か環境変数)、無ければ `$XDG_CACHE_HOME/kzpocket/sdk`、`~/.cache/kzpocket/sdk` の順。PocketJS の版
(手元のソースを直していればその内容)・環境・下の作り方の変数が違えば別のフォルダになるので、消して作り直す必要はない。

環境はコンパイラから決める (Windows x64 / x86 / ARM64・macOS・Linux・Android・iOS・Emscripten)。ほかの環境向けは次で渡す:

| 変数 | 意味 |
|---|---|
| `KZPOCKET_SDK_TRIPLE` | Rust の triple か、ターゲット定義の `.json` |
| `KZPOCKET_SDK_TOOLCHAIN` | Rust の版。空なら PocketJS の既定。nightly は日付付き (`nightly-2026-07-02` など) にすると、いつ作っても同じ版になる |
| `KZPOCKET_SDK_CARGO_ARGS` | cargo に足す引数の列 (`-Zbuild-std=core,alloc;-Zjson-target-spec` など) |
| `KZPOCKET_SDK_RUSTFLAGS` | rustc に足す引数の列 |
| `KZPOCKET_SDK_ENV` | 作るときの環境変数の列 (`名前=値`) |

この作り方の変数か `.json` を渡したときは作成済みを使わず、`PREBUILT` なら止まる。

アプリのビルドとは別に、SDK だけを作ることもできる。置き場も変数も同じで、最後の行に SDK の場所が出る。
`-DOUT=` を渡せばそこへ写す (先にあるフォルダには書かない):

```bash
cmake -DKZPOCKET_SDK_TRIPLE=x86_64-pc-windows-msvc -P tools/build_sdk.cmake
```

ソースから作るときは、最後に SDK の中の Rust の名前を SDK だけのもの (後ろに `.pocket`) に変える。別の Rust 製の
静的ライブラリと同じ exe にリンクしても、`rust_eh_personality` や標準ライブラリの関数がぶつからない。`pocket_*` の C の名前は
変えない。iOS では例外の巻き戻しの情報も外す (Apple のリンカは、1 つの実行ファイルに例外処理の関数を 3 種類までしか
入れられない)。使うのは Rust に付いている `rust-objcopy`。作る人のホームのパス (panic の位置情報に入る `.cargo` などの場所) は
`/home` に置き換えるので、リンクした実行ファイルにユーザー名は残らない。`KZPOCKET_SDK_DIR` で渡した SDK には手を加えない。

Emscripten では名前を変えない (objcopy が wasm の名前の変更に対応していない)。別の Rust 製の静的ライブラリとは一緒にリンクできない。
スレッド (`-pthread`) を使うアプリでは、SDK も共有メモリ向けに作る。Rust の nightly と rust-src が要る:

```bash
-DKZPOCKET_SDK_TOOLCHAIN=nightly "-DKZPOCKET_SDK_CARGO_ARGS=-Zbuild-std=core,alloc" "-DKZPOCKET_SDK_RUSTFLAGS=-Ctarget-feature=+atomics,+bulk-memory"
```

Rust のターゲットが入っていなければ `rustup target add --toolchain <版> <triple>` で足しておく。

#### 作成済みを公開する

Actions の `sdk` (`.github/workflows/sdk.yml`。手動) が、環境ごとに作り、`PREBUILT` で取ってリンクできるかまで確かめる。

1. `publish` を選んで動かす。Release の下書き (`pocket-sdk-<PocketJS の版>-<加工の版>`) ができる
2. 下書きを公開する
3. 一緒に付いている `pocket_sdk_prebuilt.json` を `cmake/` に入れてコミットする

公開したものは差し替えない。PocketJS の版か `PocketSdkBuild.cmake` の `_kzp_post` が変われば、別の名前で出す。
手元では `python tools/package_sdk.py build <triple> --out dist` で同じものを試せる。中にホームのパスが残っていれば止まる。
公開するのは Actions で作ったものだけにする。使用許諾は、アーカイブの `LICENSE` と `licenses/` に入る。

### コンパイラごとの注意

- MSVC では `/Zc:__cplusplus` を付ける (PocketJS の ABI ヘッダーが `__cplusplus` を見る)。`kzpocket` の PUBLIC に入れてある
- MSVC 以外では、Rust アーカイブが弱シンボルで持つ C ライブラリ名 (`memcpy` / `wcslen` / `sin` など) を objcopy の
  `--localize-symbols` で閉じ込める。閉じ込めないと実行ファイル全体がそちらを使い、wchar_t が 2 byte の機種では
  `wcslen` が狂う
- 32 bit の MSVC はスタックを 4 byte 境界にしか揃えないが、Rust 側は 8 byte 境界に無い構造体を断る。ゲストは
  `src/GuestEntry.c` を通して揃えた写しを渡す。`int64_t` や `double` を持つ PocketJS の構造体をローカル変数で
  渡すときは `alignas(8)` を付ける
- JS のスタックの上限は、`PocketView` を作ったスレッドのスタックの残りに合わせる (最大 8 MB。Windows・Linux・Android・macOS。
  ほかの環境は QuickJS の既定の 1 MB)。Windows の主スレッドは既定で 1 MB なので、深い画面を作るなら実行ファイルに
  `/STACK:8388608` を付ける (`kzpocket_sdl` をリンクすれば付く)

### kzpocket_sdl

UI を PocketJS、本文の描画と窓を SDL3 で作るデスクトップアプリ (Windows / macOS / Linux) で共通になる部品。
エンジンに組み込む場合は使わない。部品ごとの例は [docs/部品の使い方.md](docs/部品の使い方.md)。

| ヘッダー | 中身 |
|---|---|
| `kzpocket/sdl/SdlUiLayer.h` | `.pkb` を `SDL_Renderer` の上で動かす層。状態は `{"type":"state","value":…}` の 1 行で送り (同じなら送らない)、操作は JSON 1 行で受け取る。JSON の解釈はアプリが持つ。`.pkb` はパスかバイト列で渡す |
| `kzpocket/sdl/TextFieldInput.h` | 1 行の文字の欄の入力 (カーソル・選択・貼り付け・元に戻す・IME)。見た目は `ui/text-field.tsx`。編集だけの `LineEdit.h` は窓を使わない |
| `kzpocket/sdl/PopupList.h` | 欄に重ねて出す、選ぶ一覧。出す場所・スクロール・キー操作を決め、見えている行だけを UI へ渡す。見た目は `ui/popup-list.tsx` |
| `kzpocket/sdl/TableView.h` | 行と列のある表 (見るだけ)。CSV・TSV の読み取り、列の幅と折り返し、絞り込み、行の選択とコピー、スクロールを受け持ち、見えている所だけを UI へ渡す (10 万行で確認)。見た目は `ui/table-view.tsx`。つまみの寸法だけの `ScrollBar.h` はほかの所でも使える |
| `kzpocket/sdl/SdlMesh2D.h` | kzgpu の 2D メッシュの関数表を `SDL_Renderer` で実装する (D3D11/12・Metal・Vulkan・OpenGL・ソフトウェアで動く。kzgpu 本体は要らない) |
| `kzpocket/sdl/AppSupport.h` | データの根を実行ファイルの場所から探す・設定の場所 (`portable.txt` があれば隣の `settings/`)・OS の言語・Windows の親コンソールへの接続・http / https / mailto だけを開く URL・ネイティブのダイアログ (結果を SDL のイベントでメインスレッドへ戻す)・窓とレンダラー (主ディスプレイの倍率)・画面の無いところで描くメモリ上の描画面 |
| `kzpocket/sdl/FontInstaller.h` | 同じフォントを使う複数のアプリが 1 組を共用する「共有フォントフォルダ」(Windows `%LOCALAPPDATA%\wamsoft\fonts` など) へ、一覧 (`tools/fonts.json`) のフォントを入れる。OS の curl で取り (https / file だけ)、受けながら SHA-256 を計算して一覧と合えば置く。進み具合・取り消し。探す側は jtypeset の `typeset/font/font_files.hpp` |
| `kzpocket/sdl/LineProcess.h` | 子プロセスと 1 行ずつやりとりする。`poll()` を呼んだスレッドで、標準出力・標準エラーの行と終了を知らせる。行の中身 (JSON や番号付きの要求) は解釈しない。Windows でコンソールの子を起動しても窓を出さない |

## 確認

- 吉里吉里Z (krkrpocket、Windows x64、2026-12-10): 切り出す前のプラグインと比べ、CPU 版・GPU 版 (等倍・2 倍、
  Vulkan / D3D12) の出力が画素単位で一致
- 吉里吉里Z: PocketText を `ShapedTextSource` の派生に替えても、CPU 版・GPU 版の出力が画素単位で一致
- 別のエンジン (GPU 版、Windows x64、2026-12-10): `GlyphwareTextSource` + そのエンジンの QuickJS-NG (同じコミット) で、
  表示・ボタン操作・行のやりとりを確認

## 残り

- CPU 版の TEXT_RUN_XF (変換を無視している)

## ライセンス

MIT (`LICENSE`)。同梱・リンクする第三者のもの:

| もの | ライセンス |
|---|---|
| QuickJS-NG (`external/quickjs-ng`、同梱) | MIT (`external/quickjs-ng/LICENSE`) |
| PocketJS (C SDK・Rust アーカイブ、リンク) | MIT |
| kzgpu の純 C ヘッダー (`third_party/kzgpu`、写し) | MIT |
