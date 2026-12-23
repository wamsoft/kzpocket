// kzpocket_sdl で作るデスクトップアプリの見本 (docs/アプリの作り方.md)
//
// 状態はすべてここが持ち、UI (ui/main.tsx) へ丸ごと送る。UI からは操作が JSON 1 行で届く。
// 左の欄と上下の帯は UI、右の領域はアプリが SDL_Renderer で描く。
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <nlohmann/json.hpp>

#include <kzpocket/sdl/AppSupport.h>
#include <kzpocket/sdl/PopupList.h>
#include <kzpocket/sdl/SdlUiLayer.h>
#include <kzpocket/sdl/TextFieldInput.h>

#include "pocket_profile.h"

namespace ks = kzpocket::sdl;
using nlohmann::json;

namespace {

constexpr float kTop = 44, kBottom = 26, kLeft = 300;   // UI の配置 (論理 px)。state で UI へ渡す
constexpr Uint64 kActiveMs = 1000;                      // 入力のあと UI を毎フレーム動かす時間 (transition の分)
enum { kDialogOpen = 1 };

struct Color { const char *key, *name; Uint8 r, g, b; };
constexpr Color kColors[] = {{"sky", "空色", 14, 165, 233}, {"red", "赤", 239, 68, 68}, {"orange", "だいだい", 249, 115, 22},
                             {"green", "緑", 34, 197, 94}, {"purple", "紫", 168, 85, 247}, {"gray", "灰色", 100, 116, 139}};

struct Options {
    std::string snapshot;             // 窓を出さずに 1 画面を BMP にする
    std::vector<std::string> steps;   // snapshot の前に流す操作: click:X,Y / wheel:X,Y,目盛り / text:文字 /
                                      // edit:変換中の文字 / key:キー名 (例 key:Ctrl+A) / drag:X1,Y,X2 / UI の命令 (JSON)
    int width = 960, height = 600;
};

/// UI の文字のフォント。先頭が主、残りはフォールバック (無いファイルは飛ばされる)
std::vector<std::string> uiFonts() {
    return {"C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/seguisym.ttf",
            "/System/Library/Fonts/ヒラギノ角ゴシック W4.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc"};
}

class App {
public:
    explicit App(Options o) : opt_(std::move(o)) {}
    ~App() {
        field_.reset();
        ui_.reset();   // レンダラーより先に壊す
        aw_.destroy();
        SDL_Quit();
    }

    int run() {
        const std::string root = ks::findAppRoot("data/kzhello.pkb");
        if (root.empty()) throw std::runtime_error("data/kzhello.pkb not found (run kzpocket's tools/build_ui.sh)");
        const bool snapshot = !opt_.snapshot.empty();
        if (snapshot) {
            aw_ = ks::createSnapshotTarget(opt_.width, opt_.height);
        } else {
            SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");   // 変換中の文字は欄の中に自分で出す
            if (!SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(std::string("SDL_Init: ") + SDL_GetError());
            ks::AppWindowOptions wo;
            wo.title = "kzhello";
            wo.width = opt_.width;
            wo.height = opt_.height;
            aw_ = ks::createAppWindow(wo);
            dialogs_ = std::make_unique<ks::NativeDialogs>();
        }
        ui_ = std::make_unique<ks::SdlUiLayer>(aw_.renderer, KZPOCKET_PROFILE(pocket_profile),
                                               root + "/data/kzhello.pkb", uiFonts());
        field_ = std::make_unique<ks::TextFieldInput>(aw_.window, [this](const std::string& s) { return ui_->TextWidth(s); });
        popup_ = std::make_unique<ks::PopupList>([this](const std::string& s) { return ui_->TextWidth(s); });
        for (int i = 1; i <= 30; ++i) items_.push_back("項目 " + std::to_string(i));
        layout();
        return snapshot ? runSnapshot() : runWindow();
    }

private:
    // ---- 大きさ。単位は 3 つ: 窓の座標 (SDL のイベント)・画素 (描画)・論理 px (UI)
    void layout() {
        int ww = 0, wh = 0, pw = 0, ph = 0;
        if (aw_.window) {
            SDL_GetWindowSize(aw_.window, &ww, &wh);
            SDL_GetWindowSizeInPixels(aw_.window, &pw, &ph);
            scale_ = SDL_GetWindowDisplayScale(aw_.window);   // 論理 px → 画素
            if (scale_ <= 0) scale_ = 1;
        } else {
            ww = pw = opt_.width;
            wh = ph = opt_.height;
        }
        if (ww <= 0 || pw <= 0) return;   // 最小化
        winPerPt_ = scale_ * static_cast<float>(ww) / static_cast<float>(pw);   // 論理 px → 窓の座標
        width_ = std::floor(static_cast<float>(pw) / scale_);
        height_ = std::floor(static_cast<float>(ph) / scale_);
    }

    bool inCanvas(float x, float y) const { return x >= kLeft && y >= kTop && y < height_ - kBottom; }

    // ---- UI との受け渡し
    json stateJson() const {
        return {{"width", width_}, {"height", height_}, {"top", kTop}, {"bottom", kBottom}, {"left", kLeft},
                {"count", count_}, {"input", input_}, {"field", json::parse(field_->StateJson(), nullptr, false)},
                {"popup", json::parse(popup_->StateJson(), nullptr, false)}, {"colorName", color().name},
                {"items", items_}, {"status", status_}};
    }

    void handleCommand(const json& c) {
        const std::string type = c.value("type", "");
        if (type == "count") {
            count_ = std::clamp(count_ + c.value("delta", 0), 0, 20);
        } else if (type == "open") {
            static const SDL_DialogFileFilter filters[] = {{"All files", "*"}};
            if (dialogs_) dialogs_->openFile(aw_.window, kDialogOpen, filters, 1);
        } else if (type == "field") {
            handleField(c);
        } else if (type == "popup") {
            handlePopup(c);
        } else if (type == "add") {
            addItem();
        } else if (type == "remove") {
            const int i = c.value("index", -1);   // UI から届く値は範囲を確かめる
            if (i >= 0 && i < static_cast<int>(items_.size())) items_.erase(items_.begin() + i);
        }
    }

    /// 1 フレーム: 状態を送り、ポインタを渡して進め、届いた操作を実行する
    void pumpUi() {
        // 不正な UTF-8 が混ざっても投げないように replace にする
        ui_->SetState(stateJson().dump(-1, ' ', false, json::error_handler_t::replace));
        ui_->SetPointer(mouseX_, mouseY_, mouseDown_);
        ui_->Tick();
        std::string line;
        while (ui_->Receive(line)) {
            const json c = json::parse(line, nullptr, false);
            if (c.is_object()) handleCommand(c);
        }
        field_->Update(winPerPt_);
    }

    // ---- 文字の欄。編集・IME・貼り付けは field_ が受け、入力中の様子を状態で UI へ送る
    void handleField(const json& c) {
        const std::string event = c.value("event", ""), name = c.value("name", "");
        const std::vector<float> b = c.value("box", std::vector<float>{});
        if (b.size() != 4) return;
        const ks::TextFieldInput::Box box{b[0], b[1], b[2], b[3]};
        const float x = c.value("x", 0.0f);
        if (event == "press") field_->Press(name, input_, box, x);   // 欄が増えたら name で文字列を選ぶ
        else if (event == "drag") field_->Drag(x);
        else field_->SetBox(name, box);
    }

    // ---- 重ねて出す一覧。欄が押されたら中身を渡して開き、選ばれたら自分の値にする
    const Color& color() const {
        for (const Color& c : kColors)
            if (color_ == c.key) return c;
        return kColors[0];
    }
    void handlePopup(const json& c) {
        const std::string event = c.value("event", "");
        if (event == "pick") return popupDone(popup_->Pick(c.value("index", -1)));
        if (event != "open") return popup_->Close();
        const std::vector<float> b = c.value("box", std::vector<float>{});
        if (b.size() != 4) return;
        std::vector<ks::PopupList::Item> items;   // 欄が増えたら name で中身を選ぶ
        for (const Color& k : kColors) items.push_back({k.key, k.name});
        popup_->Open(c.value("name", ""), std::move(items), color_, {b[0], b[1], b[2], b[3]}, {4, 4, width_ - 8, height_ - 8});
    }
    void popupDone(ks::PopupList::Result r) {
        if (r == ks::PopupList::Result::Chosen && popup_->Name() == "color") color_ = popup_->Value();
    }

    void addItem() {
        if (input_.empty()) return;
        items_.insert(items_.begin(), input_);
        status_ = "足しました: " + input_;
        input_.clear();
        if (field_->Focused("item")) field_->SetText("");
    }

    // ---- 入力
    void handleEvent(const SDL_Event& e) {
        ks::NativeDialogs::Result r;
        if (dialogs_ && dialogs_->take(e, r)) {
            if (r.request == kDialogOpen && !r.paths.empty()) status_ = r.paths[0];
            return;
        }
        if (const auto p = popup_->HandleEvent(e); p != ks::PopupList::Result::Ignored) return popupDone(p);
        switch (field_->HandleEvent(e)) {
        case ks::TextFieldInput::Result::Ignored: break;
        case ks::TextFieldInput::Result::Changed: input_ = field_->Text(); return;
        case ks::TextFieldInput::Result::Submit: addItem(); return;
        case ks::TextFieldInput::Result::Cancel: field_->Blur(); return;
        default: return;
        }
        switch (e.type) {
        case SDL_EVENT_QUIT: quit_ = true; break;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: layout(); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: mouseX_ = mouseY_ = -1; break;
        case SDL_EVENT_MOUSE_MOTION: movePointer(e.motion.x, e.motion.y); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            movePointer(e.button.x, e.button.y);
            if (e.button.button != SDL_BUTTON_LEFT) break;
            mouseDown_ = e.button.down;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (inCanvas(mouseX_, mouseY_)) count_ = std::clamp(count_ + (e.wheel.y > 0 ? 1 : -1), 0, 20);
            else ui_->AddScroll(-e.wheel.x * ks::kWheelPoints, -e.wheel.y * ks::kWheelPoints);
            break;
        default: break;
        }
    }
    void movePointer(float x, float y) {
        mouseX_ = x / winPerPt_;
        mouseY_ = y / winPerPt_;
    }

    // ---- 描画。アプリの絵を先に描き、UI を上に重ねる
    void draw() {
        SDL_Renderer* r = aw_.renderer;
        SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
        SDL_RenderClear(r);
        for (int i = 0; i < count_; ++i) {
            const SDL_FRect box{(kLeft + 24 + static_cast<float>(i % 8) * 56) * scale_,
                                (kTop + 24 + static_cast<float>(i / 8) * 56) * scale_, 44 * scale_, 44 * scale_};
            SDL_SetRenderDrawColor(r, color().r, color().g, color().b, 255);
            SDL_RenderFillRect(r, &box);
        }
        ui_->Draw(scale_);
        if (aw_.window) SDL_RenderPresent(r);
    }

    // ---- ループ
    int runWindow() {
        Uint64 last = SDL_GetTicks();
        while (!quit_) {
            // 入力のあとしばらくは毎フレーム、何も無ければイベントを待つ (CPU を使わない)
            const bool active = SDL_GetTicks() - last < kActiveMs;
            SDL_Event e;
            if (active ? SDL_PollEvent(&e) : SDL_WaitEvent(&e)) {
                last = SDL_GetTicks();
                do {
                    handleEvent(e);
                    // 押す・離すが同じフレームに入ると UI に押下が見えない。ボタンの変化ごとに 1 フレーム進める
                    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) pumpUi();
                } while (SDL_PollEvent(&e));
            }
            pumpUi();
            draw();   // vsync で待つ
        }
        return 0;
    }

    int runSnapshot() {
        auto frames = [this](int n) { for (int i = 0; i < n; ++i) pumpUi(); };
        frames(10);   // UI が状態を受けて組み上がるまで
        for (const std::string& s : opt_.steps) {
            // 窓のときと同じ道を通るように、SDL のイベントを作って handleEvent へ渡す
            float x = 0, y = 0, dy = 0;
            SDL_Event e{};
            if (std::sscanf(s.c_str(), "click:%f,%f", &x, &y) == 2) {
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x;
                e.button.y = y;
                for (const bool down : {true, false}) {
                    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                    e.button.down = down;
                    handleEvent(e);
                    pumpUi();
                }
            } else if (std::sscanf(s.c_str(), "wheel:%f,%f,%f", &x, &y, &dy) == 3) {
                movePointer(x, y);
                e.type = SDL_EVENT_MOUSE_WHEEL;
                e.wheel.y = dy;
                handleEvent(e);
            } else if (float x2 = 0; std::sscanf(s.c_str(), "drag:%f,%f,%f", &x, &y, &x2) == 3) {
                e.button.button = SDL_BUTTON_LEFT;
                e.button.y = y;
                for (int i = 0; i < 3; ++i) {   // 押す・動かす・離す
                    e.type = i == 0 ? SDL_EVENT_MOUSE_BUTTON_DOWN : i == 1 ? SDL_EVENT_MOUSE_MOTION : SDL_EVENT_MOUSE_BUTTON_UP;
                    if (i == 1) {
                        e.motion.x = x2;
                        e.motion.y = y;
                    } else {
                        e.button.button = SDL_BUTTON_LEFT;
                        e.button.down = i == 0;
                        e.button.x = i == 0 ? x : x2;
                        e.button.y = y;
                    }
                    handleEvent(e);
                    pumpUi();
                }
            } else if (s.rfind("edit:", 0) == 0) {
                e.type = SDL_EVENT_TEXT_EDITING;
                e.edit.text = s.c_str() + 5;
                e.edit.start = -1;
                handleEvent(e);
            } else if (s.rfind("key:", 0) == 0) {
                std::string k = s.substr(4);
                for (const auto& [prefix, mod] : {std::pair{"Ctrl+", SDL_KMOD_LCTRL}, std::pair{"Shift+", SDL_KMOD_LSHIFT}})
                    if (k.rfind(prefix, 0) == 0) {
                        k.erase(0, std::strlen(prefix));
                        e.key.mod |= mod;
                    }
                e.type = SDL_EVENT_KEY_DOWN;
                e.key.key = SDL_GetKeyFromName(k.c_str());
                handleEvent(e);
            } else if (s.rfind("text:", 0) == 0) {
                e.type = SDL_EVENT_TEXT_INPUT;
                e.text.text = s.c_str() + 5;
                handleEvent(e);
            } else {
                const json c = json::parse(s, nullptr, false);
                if (!c.is_object()) throw std::runtime_error("bad --step: " + s);
                handleCommand(c);
            }
            frames(5);
        }
        frames(20);   // transition が終わるまで
        draw();
        if (!ks::saveSnapshotBmp(aw_, opt_.snapshot)) throw std::runtime_error("cannot write " + opt_.snapshot);
        std::printf("%s\n", stateJson().dump().c_str());
        return 0;
    }

    Options opt_;
    ks::AppWindow aw_;
    std::unique_ptr<ks::SdlUiLayer> ui_;
    std::unique_ptr<ks::NativeDialogs> dialogs_;
    std::unique_ptr<ks::TextFieldInput> field_;
    std::unique_ptr<ks::PopupList> popup_;
    float scale_ = 1, winPerPt_ = 1, width_ = 0, height_ = 0;
    float mouseX_ = -1, mouseY_ = -1;
    bool mouseDown_ = false, quit_ = false;

    int count_ = 3;
    std::string color_ = "sky", input_, status_ = "準備ができました";
    std::vector<std::string> items_;
};

} // namespace

int main(int argc, char** argv) {
    ks::attachParentConsole();
    Options o;
    for (int i = 1; i + 1 < argc; i += 2) {   // SDL_main が UTF-8 で渡してくれる
        const std::string a = argv[i], v = argv[i + 1];
        if (a == "--snapshot") o.snapshot = v;
        else if (a == "--step") o.steps.push_back(v);
        else if (a == "--view") std::sscanf(v.c_str(), "%dx%d", &o.width, &o.height);
    }
    try {
        return App(o).run();
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "kzhello: %s\n", ex.what());
        // GUI の exe はダブルクリックで起動すると標準エラーが見えない
        if (o.snapshot.empty()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "kzhello", ex.what(), nullptr);
        return 1;
    }
}
