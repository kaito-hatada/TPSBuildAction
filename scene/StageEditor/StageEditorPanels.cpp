// -----------------------------
//  エディタの画面(ツールバー・SceneView・GameView・階層・Inspector・パレット・コンソール)。
//  StageEditorController の一部。分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"
#include "Application.h"
#include "system/GamepadInput.h"
#include "system/FrameProfiler.h"

namespace
{
// SceneView / GameView の絵を透け具合を使わずに貼る(下の方で定義)。
void DrawOpaqueImage(ImTextureID texture, const ImVec2& size);
}

using namespace StageEditorInternal;

// =============================================================
void StageEditorController::ComputeLayout()
{
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());

    // F11 最大化中: 左を大きな SceneView(または GameView)、右に Palette / Hierarchy / Inspector を
    // 細めに残す。GameView / Console / Debug Info は隠す(w=0 のパネルは Draw 側で描画スキップ)。
    if (m_maxPanel != MaxPanel::None) {
        const float top0 = kToolbarHeight;
        const float ch0 = std::max(120.0f, H - top0);
        const PanelRect hidden{ 0.0f, top0, 0.0f, 0.0f };

        // GameView の最大化は録画・スクショ用なので、右のパネルも隠してツールバー下の全幅を使う。
        if (m_maxPanel == MaxPanel::GameView) {
            m_layout.sceneView = hidden;
            m_layout.gameView  = { 0.0f, top0, W, ch0 };
            m_layout.palette   = hidden;
            m_layout.hierarchy = hidden;
            m_layout.inspector = hidden;
            m_layout.console   = hidden;
            m_layout.debugInfo = hidden;
            return;
        }

        m_maxFracScene = std::clamp(m_maxFracScene, 0.25f, 0.80f);
        m_maxFracPalette = std::clamp(m_maxFracPalette, 0.06f, 0.30f);
        m_maxFracHierarchy = std::clamp(m_maxFracHierarchy, 0.06f, 0.30f);
        m_maxFracInspector = std::clamp(m_maxFracInspector, 0.08f, 0.40f);
        const float mSum = m_maxFracScene + m_maxFracPalette + m_maxFracHierarchy + m_maxFracInspector;
        const float mainW = std::floor(W * m_maxFracScene / mSum);
        const float palW  = std::floor(W * m_maxFracPalette / mSum);
        const float hierW = std::floor(W * m_maxFracHierarchy / mSum);
        const float inspW = std::max(120.0f, W - mainW - palW - hierW);
        const float xPal = mainW;
        const float xHier = xPal + palW;
        const float xInsp = xHier + hierW;
        const PanelRect mainRect{ 0.0f, top0, mainW, ch0 };

        m_layout.sceneView = (m_maxPanel == MaxPanel::SceneView) ? mainRect : hidden;
        m_layout.gameView  = (m_maxPanel == MaxPanel::GameView)  ? mainRect : hidden;
        m_layout.palette   = { xPal,  top0, palW,  ch0 };
        m_layout.hierarchy = { xHier, top0, hierW, ch0 };
        m_layout.inspector = { xInsp, top0, inspW, ch0 };
        m_layout.console   = hidden;
        m_layout.debugInfo = hidden;
        return;
    }

    const float top = kToolbarHeight;         // ツールバー直下から
    const float ch = std::max(120.0f, H - top);

    // 列比率をクランプ(各列と Inspector 列が潰れないように)。
    m_colFrac0 = std::clamp(m_colFrac0, 0.12f, 0.75f);
    m_colFrac1 = std::clamp(m_colFrac1, 0.06f, 0.40f);
    m_colFrac2 = std::clamp(m_colFrac2, 0.06f, 0.40f);
    float used = m_colFrac0 + m_colFrac1 + m_colFrac2;
    if (used > 0.92f) {
        const float scale = 0.92f / used;
        m_colFrac0 *= scale; m_colFrac1 *= scale; m_colFrac2 *= scale;
        used = m_colFrac0 + m_colFrac1 + m_colFrac2;
    }
    m_splitSceneGame = std::clamp(m_splitSceneGame, 0.15f, 0.85f);
    m_splitHierConsole = std::clamp(m_splitHierConsole, 0.15f, 0.85f);

    const float c0w = std::floor(W * m_colFrac0);
    const float c1w = std::floor(W * m_colFrac1);
    const float c2w = std::floor(W * m_colFrac2);
    const float c3w = W - c0w - c1w - c2w;

    const float x0 = 0.0f;
    const float x1 = x0 + c0w;
    const float x2 = x1 + c1w;
    const float x3 = x2 + c2w;

    // 列0: SceneView(上) / GameView(下)
    const float sceneH = std::floor(ch * m_splitSceneGame);
    m_layout.sceneView = { x0, top, c0w, sceneH };
    m_layout.gameView  = { x0, top + sceneH, c0w, ch - sceneH };

    // 列1: Palette(列いっぱい)
    m_layout.palette = { x1, top, c1w, ch };

    // 列2: Hierarchy(上) / Console(下)
    const float hierH = std::floor(ch * m_splitHierConsole);
    m_layout.hierarchy = { x2, top, c2w, hierH };
    m_layout.console   = { x2, top + hierH, c2w, ch - hierH };

    // 列3: Debug Information(固定高) / Inspector(残り)
    m_layout.debugInfo = { x3, top, c3w, kDebugInfoHeight };
    m_layout.inspector = { x3, top + kDebugInfoHeight, c3w, ch - kDebugInfoHeight };
}

void StageEditorController::DrawBackdrop()
{
    // 全ウィンドウの背面へ暗色を敷く。パネル間に隙間が出ても青い下地が見えないようにする。
    // ウィンドウではなく背景ドローリストへ直接描くので z 順の影響を受けない。
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(W, H), IM_COL32(23, 26, 31, 255));
}

void StageEditorController::DrawSplitters()
{
    const ImGuiIO& io = ImGui::GetIO();
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());
    const float top = kToolbarHeight;
    const float ch = std::max(120.0f, H - top);

    // 細い透明ウィンドウ + InvisibleButton で 1 本のスプリッターを処理する。
    // horizontal=false: 縦バー(左右の列幅を変更) / true: 横バー(上下の高さを変更)
    auto splitter = [&](const char* id, float x, float y, float bw, float bh,
                        bool horizontal, float* frac, float pixelsPerUnit,
                        float* frac2 /*相手側。null なら暗黙の残り列*/) {
        // 0 サイズだと InvisibleButton が assert する。畳まれた列は無視。
        if (bw <= 0.0f || bh <= 0.0f) {
            return;
        }
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(bw, bh), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        constexpr ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::Begin(id, nullptr, flags);

        ImGui::InvisibleButton("h", ImVec2(bw, bh));
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        if (hovered || active) {
            ImGui::SetMouseCursor(horizontal ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
        }
        if (active && pixelsPerUnit > 1.0f) {
            const float d = (horizontal ? io.MouseDelta.y : io.MouseDelta.x) / pixelsPerUnit;
            *frac += d;
            if (frac2) { *frac2 -= d; }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 pmin = ImGui::GetWindowPos();
        const ImVec2 pmax(pmin.x + bw, pmin.y + bh);
        const ImU32 col = active ? IM_COL32(90, 140, 210, 255)
                        : hovered ? IM_COL32(110, 125, 150, 255)
                                  : IM_COL32(48, 54, 66, 255);
        dl->AddRectFilled(pmin, pmax, col);

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    };

    const float t = kSplitterThickness;

    // F11 最大化中: 右3パネル(Palette / Hierarchy / Inspector)の幅だけドラッグで変えられる。
    // (SceneView / GameView の高さ分割・列の縦バーは畳まれた他パネルが無いので不要。)
    if (m_maxPanel == MaxPanel::GameView) {
        return;   // GameView の最大化は全幅で、分割するパネルが無い
    }
    if (m_maxPanel != MaxPanel::None) {
        const PanelRect& mainR = m_layout.sceneView;
        splitter("##maxSplitMain", mainR.x + mainR.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracScene, W, &m_maxFracPalette);
        splitter("##maxSplitPal", m_layout.palette.x + m_layout.palette.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracPalette, W, &m_maxFracHierarchy);
        splitter("##maxSplitHier", m_layout.hierarchy.x + m_layout.hierarchy.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracHierarchy, W, &m_maxFracInspector);
        return;
    }

    // 縦バー: 列0|列1, 列1|列2, 列2|列3
    splitter("##splitCol0", m_layout.sceneView.x + m_layout.sceneView.w - t * 0.5f, top, t, ch,
             false, &m_colFrac0, W, &m_colFrac1);
    splitter("##splitCol1", m_layout.palette.x + m_layout.palette.w - t * 0.5f, top, t, ch,
             false, &m_colFrac1, W, &m_colFrac2);
    splitter("##splitCol2", m_layout.hierarchy.x + m_layout.hierarchy.w - t * 0.5f, top, t, ch,
             false, &m_colFrac2, W, nullptr);

    // 横バー: SceneView|GameView, Hierarchy|Console
    splitter("##splitSceneGame", m_layout.sceneView.x, m_layout.gameView.y - t * 0.5f,
             m_layout.sceneView.w, t, true, &m_splitSceneGame, ch, nullptr);
    splitter("##splitHierConsole", m_layout.hierarchy.x, m_layout.console.y - t * 0.5f,
             m_layout.hierarchy.w, t, true, &m_splitHierConsole, ch, nullptr);
}

void StageEditorController::DrawDebugInfoPanel()
{
    const ImGuiIO& io = ImGui::GetIO();
    const float fps = std::max(io.Framerate, 0.0001f);

    // GameView 最大化中は Debug Information パネルごと隠れる(レイアウトで w=h=0 にしている)。
    // 録画・スクショはこのモードで撮るため、FPS が読めるよう GameView の右上へ重ねて出す。
    // ウィンドウではなく前面ドローリストへ直接描くので、GameView のクリックフォーカスを奪わない。
    if (m_maxPanel == MaxPanel::GameView) {
        const PanelRect& g = m_layout.gameView;
        if (g.w < 1.0f || g.h < 1.0f) { return; }

        char text[64];
        std::snprintf(text, sizeof(text), "%.1f FPS  /  %.2f ms/frame", fps, 1000.0f / fps);

        constexpr float kPad = 8.0f;      // 背景の内側余白
        constexpr float kMargin = 10.0f;  // GameView の縁からの距離
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 tl(g.x + g.w - kMargin - textSize.x - kPad * 2.0f, g.y + kMargin);
        const ImVec2 br(tl.x + textSize.x + kPad * 2.0f, tl.y + textSize.y + kPad * 2.0f);

        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        drawList->AddRectFilled(tl, br, IM_COL32(0, 0, 0, 140), 4.0f);
        drawList->AddText(ImVec2(tl.x + kPad, tl.y + kPad), IM_COL32(255, 255, 255, 235), text);
        return;
    }

    const PanelRect& r = m_layout.debugInfo;
    if (r.w < 1.0f || r.h < 1.0f) { return; }   // 最大化中など、隠すパネルは描かない
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h), ImGuiCond_Always);
    ImGui::Begin("Debug Information###StageEditerDebugInfo", nullptr, kPanelFlags);

    ImGui::Text("%.1f FPS  /  %.2f ms/frame", fps, 1000.0f / fps);
    // FPS の計測(2026-11-19): 直近2秒の最悪の ms と 60FPS を割ったフレーム数。ボタンか F6 で部分ごとの内訳を出す。
    ImGui::SameLine();
    if (ImGui::SmallButton(reinterpret_cast<const char*>(u8"計測 (F6)"))) {
        FrameProfiler::ToggleOverlay();
    }
    ImGui::TextWrapped("%s", FrameProfiler::GetSummaryLine().c_str());

    ImGui::End();
}

void StageEditorController::DrawToolbar()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_HorizontalScrollbar;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, kToolbarHeight), ImGuiCond_Always);
    ImGui::Begin("##StageEditerToolbar", nullptr, flags);

    // --- 見た目ヘルパ ---
    // グループ見出し(細い "|" の代わり)。sameLine=false で行頭に置く。
    auto group = [](const char* label, bool sameLine = true) {
        if (sameLine) { ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine(); }
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
    };
    // 種類が一目で分かるよう色を付けたボタン。緑=前進/確定, 赤=停止/破棄。
    const ImVec4 kGreen(0.18f, 0.42f, 0.24f, 1.0f);
    const ImVec4 kRed(0.55f, 0.20f, 0.20f, 1.0f);
    const ImVec4 kBlue(0.25f, 0.5f, 0.85f, 1.0f);   // 選択中のギズモ / Pause
    auto tintButton = [](const char* label, const ImVec4& col, const ImVec2& size) -> bool {
        ImGui::PushStyleColor(ImGuiCol_Button, col);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
            ImVec4(std::min(col.x * 1.3f, 1.0f), std::min(col.y * 1.3f, 1.0f), std::min(col.z * 1.3f, 1.0f), 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
            ImVec4(col.x * 0.8f, col.y * 0.8f, col.z * 0.8f, 1.0f));
        const bool clicked = ImGui::Button(label, size);
        ImGui::PopStyleColor(3);
        return clicked;
    };

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("STAGE EDITOR");

    // ============ 1 段目: Scene / 実行 / 履歴 / 表示 / 反映 ============
    group("scene");
    const StageId current = m_owner.m_currentStageId;
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::BeginCombo("##scene", StageDisplayName(current))) {
        const StageId options[] = {
            StageId::Tutorial1, StageId::Tutorial2, StageId::Tutorial3,
            StageId::Tutorial, StageId::Stage1, StageId::Prototype, StageId::FreeBuild };
        for (StageId option : options) {
            const bool sel = (option == current);
            if (ImGui::Selectable(StageDisplayName(option), sel) && option != current) {
                RequestLeave(LeaveAction::Stage, option);   // 未保存があれば確かめてから切り替える
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("%s", U8(u8"編集するステージ。切り替えると読み直します"));

    group("run");
    ImGui::BeginDisabled(m_playing);
    if (tintButton("Play  Shift+Space", kGreen, ImVec2(136.0f, 0.0f))) { RequestPlay(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイを開始し、キャラクターを操作できる状態にします（Shift+Space）"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_playing);
    if (tintButton("Stop", kRed, ImVec2(58.0f, 0.0f))) { RequestStop(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイを終了して編集モードに戻ります"));

    // F3: Pause / Step / Revert(Play 中のみ)
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_playing);
    {
        const bool paused = m_editorPaused;
        if (paused) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button(paused ? "Resume" : "Pause", ImVec2(64.0f, 0.0f))) { SetEditorPaused(!paused); }
        if (paused) ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"ゲームの更新だけ止めます（SceneView での編集は続けられます）"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_editorPaused);
    if (ImGui::Button("Step", ImVec2(48.0f, 0.0f))) { RequestStep(1); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"1フレームだけ進めます（ポーズ中のみ使えます）"));
    ImGui::SameLine();
    if (ImGui::Button("Revert", ImVec2(60.0f, 0.0f))) { RevertRuntimeEdit(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイ開始時点の状態に戻します"));

    // F4: Undo / Redo
    group("edit");
    ImGui::BeginDisabled(!CanUndo());
    if (ImGui::Button("Undo  Ctrl+Z")) { Undo(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"直前の編集操作を取り消します"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!CanRedo());
    if (ImGui::Button("Redo  Ctrl+Y")) { Redo(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"取り消した編集をやり直します"));

    group("view");
    if (ImGui::Button(m_maxPanel == MaxPanel::SceneView ? "Restore  F11" : "Maximize  F11")) {
        ToggleMaximize(MaxPanel::SceneView);
    }
    ImGui::SetItemTooltip("%s", U8(u8"SceneView を画面いっぱいに広げます（もう一度押すと元に戻します）"));
    ImGui::SameLine();
    if (ImGui::Button(m_maxPanel == MaxPanel::GameView ? "Restore  Shift+F11" : "Game Max  Shift+F11")) {
        ToggleMaximize(MaxPanel::GameView);
    }
    ImGui::SetItemTooltip("%s", U8(u8"GameView だけを画面の横幅いっぱいに広げます（録画・スクショ用。もう一度押すと元に戻します）"));

    group("stage");
    if (tintButton("Apply To Stage", kGreen, ImVec2(120.0f, 0.0f))) {
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
    }
    ImGui::SetItemTooltip("%s", U8(u8"編集した内容をステージ本体に反映します（確認ダイアログが出ます）"));
    ImGui::SameLine();
    ImGui::BeginDisabled(m_playing);
    if (tintButton("Reset", kRed, ImVec2(60.0f, 0.0f))) {
        m_resetConfirmOpen = true;
        ImGui::OpenPopup(U8(u8"ステージ配置をリセット###ResetStageLayout"));
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"シーン開始時の状態にすべて戻します（未反映の編集は消えます）"));

    // 録画・通しプレイ用: エディタを閉じて、タイトル→ステージ選択→ゲーム→クリアの本編の流れへ入る。
    ImGui::SameLine();
    ImGui::BeginDisabled(m_playing);
    if (ImGui::Button("Title")) {
        if (HasUnsavedChanges()) {
            RequestLeave(LeaveAction::Title);   // 未保存の確認の窓を出す
        }
        else {
            ImGui::OpenPopup(U8(u8"タイトルへ移動###GoToTitle"));
        }
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"エディタを閉じてタイトル画面へ移ります（録画・通しプレイ用）"));
    // 未保存の変更がある間だけ、黄色い字で知らせる(保存は Apply To Stage)。
    Application::ConsumeCloseRequest();
    if (HasUnsavedChanges()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), U8(u8"[未保存] %s"), GetUnsavedSummary().c_str());
        ImGui::SetItemTooltip("%s", U8(u8"Apply To Stage で保存できます。タイトルへ移る・ステージを切り替える・閉じる時は確認が出ます"));
    }
    if (ImGui::BeginPopupModal(U8(u8"タイトルへ移動###GoToTitle"), nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(U8(u8"エディタを閉じてタイトル画面へ移ります。"));
        ImGui::TextDisabled("%s", U8(u8"Apply To Stage していない編集は消えます。"));
        ImGui::TextDisabled("%s", U8(u8"エディタへ戻るには、ゲームを起動し直してください。"));
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(100.0f, 0.0f))) {
            // 次に GameScene を開いた時にエディタとして開かないよう、エディタのフラグを下ろす。
            StageSelection::ClearStageEditorEditor();
            SceneManager::RequestSceneChange("TitleScene");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal(U8(u8"ステージ配置をリセット###ResetStageLayout"), &m_resetConfirmOpen,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(U8(u8"シーン開始時点の配置に全ピースを戻します。"));
        ImGui::TextDisabled("%s", U8(u8"未保存の編集（move / rotate / scale / add / delete）は破棄されます。"));
        ImGui::TextDisabled("%s", U8(u8"Play 中に開けた壁の穴・建てた壁も元に戻します。"));
        ImGui::Separator();
        if (ImGui::Button("Reset", ImVec2(100.0f, 0.0f))) {
            ResetToBaseline();
            m_resetConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            m_resetConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // ============ 2 段目: ギズモ / スナップ / 表示 ============
    group("gizmo", false);
    {
        const bool handActive = m_handToolActive;
        if (handActive) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button("Hand  Q")) { m_handToolActive = true; }
        if (handActive) ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"視点を動かすだけのモードです。オブジェクトは選択しません"));
    const char* modeNames[] = { "Move  W", "Rotate  E", "Scale  R" };
    const char* modeTips[] = {
        U8(u8"移動ギズモ。矢印で軸方向、面で平面方向にオブジェクトを動かします"),
        U8(u8"回転ギズモ。Y軸まわりに90度ずつ回します"),
        U8(u8"拡大縮小ギズモ。軸ごと、または全体を均一に拡大縮小します"),
    };
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        const bool active = (!m_handToolActive && static_cast<int>(m_gizmoMode) == i);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button(modeNames[i])) { m_gizmoMode = static_cast<GizmoMode>(i); m_handToolActive = false; }
        if (active) ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s", modeTips[i]);
    }

    group("snap");
    ImGui::Checkbox("Move", &m_moveSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"移動量を右で指定した幅（px）に吸着させます（幅はステージのファイルの数。大きさと速さがオンの時は倍率を掛けた幅で動く）"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::DragFloat("##movesnap", &m_moveSnap, 1.0f, 1.0f, 300.0f, "%.0f px");
    ImGui::SetItemTooltip("%s", U8(u8"Move スナップの吸着幅（px）"));
    ImGui::SameLine();
    ImGui::Checkbox("Floor", &m_floorSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"下にある床の上面に吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &m_gridSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"グリッドのマスに吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Line", &m_softGridSnap);
    ImGui::SetItemTooltip("%s", U8(u8"グリッドの線にゆるく吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Edge", &m_edgeSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"近くにある壁や床のふちに吸着させます"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(64.0f);
    ImGui::DragFloat("##edgesnap", &m_edgeSnapDist, 1.0f, 2.0f, 200.0f, "%.0f px");
    ImGui::SetItemTooltip("%s", U8(u8"Edge スナップが効く距離（px）"));

    group("display");
    ImGui::Checkbox("Show Grid", &m_showSceneGrid);
    ImGui::SetItemTooltip("%s", U8(u8"SceneView にグリッドを表示します"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_showSceneGrid);
    ImGui::Checkbox("Full", &m_showFullGrid);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"グリッドを広い範囲まで表示します"));
    ImGui::SameLine();
    ImGui::Checkbox("Cam Frustum", &m_showCameraGizmo);
    ImGui::SetItemTooltip("%s", U8(u8"GameView カメラが映す範囲を SceneView に線で表示します"));
    ImGui::SameLine();
    // 各 View の下に置いていたフッター(操作早見表 / カメラ距離 / 選択状態 / GameView のフォーカス案内)は
    // 3D 表示の高さを削っていた(SceneView 136px / GameView 44px)ため、状態はここへ、早見表は「?」へ移した。
    // 「?」の表記は固定にし、ON の時はボタン色で示す(表記が伸びると右端の状態表示が押し出されるため)。
    const bool helpOn = m_showViewHelp;
    if (helpOn) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    if (ImGui::Button("?")) {
        m_showViewHelp = !m_showViewHelp;
    }
    if (helpOn) {
        ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"SceneView に操作早見表とカメラ情報を重ねて表示します"));
    ImGui::SameLine();
    if (!m_playing) {
        ImGui::TextDisabled("EDIT (frozen)");
    }
    else if (m_editorPaused) {
        ImGui::TextDisabled("PAUSED");
    }
    else if (m_gameViewFocused) {
        ImGui::TextDisabled("PLAYING");
    }
    else {
        // フォーカスが外れているとキャラが動かない理由がここで分かるよう目立たせる。
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "PLAYING - click GameView");
    }
    // 選択状態は Inspector にも出ているので、ツールバーに収まる時だけ表示する
    // (狭い画面で右端からはみ出して見えなくなるだけなら出さない)。
    char selectionText[160] = "";
    if (m_selected) {
        const BuildingPiecePlacement& p = m_selected->GetPlacement();
        std::snprintf(selectionText, sizeof(selectionText), "|  Selected: %s  pos %.0f/%.0f/%.0f  yaw %d",
            TypeName(p.type), p.position.x, p.position.y, p.position.z, p.yawQuarterTurns);
    }
    else if (m_playerSelected) {
        std::snprintf(selectionText, sizeof(selectionText), "|  Selected: Player");
    }
    else if (m_buildingSelected) {
        std::snprintf(selectionText, sizeof(selectionText), "%s", U8(u8"|  Selected: 建築"));
    }
    if (selectionText[0] != '\0') {
        ImGui::SameLine();
        const float visibleRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        if (ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(selectionText).x <= visibleRight) {
            ImGui::TextDisabled("%s", selectionText);
        }
    }

    ImGui::End();
}

void StageEditorController::DrawSceneViewPanel()
{
    const PanelRect& rect = m_layout.sceneView;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }   // GameView 最大化中は SceneView を描かない
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    // NoScroll* : ホイールがウィンドウスクロールに消費されずカメラズームへ回るようにする。
    ImGui::Begin("SceneView###StageEditorSceneView", nullptr,
        kPanelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageW = std::max(64, static_cast<int>(avail.x));
    const int imageH = std::max(64, static_cast<int>(avail.y - kSceneViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageW), static_cast<float>(imageH));

    const Matrix4x4 view = BuildSceneViewMatrix();
    const Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(42.0f));

    EnsureTarget(m_sceneTarget, imageW, imageH);
    RenderWorldInto(m_sceneTarget, view, projection, 0);

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    if (m_sceneTarget.srv) {
        DrawOpaqueImage(reinterpret_cast<ImTextureID>(m_sceneTarget.srv.Get()), imageSize);
    }
    else {
        ImGui::Dummy(imageSize);
    }

    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetMousePos();
    const float localX = mouse.x - imageMin.x;
    const float localY = mouse.y - imageMin.y;
    // 3D 画像の矩形内にマウスがあるかを直接判定(ImGui のフォーカス/ブロック状態に左右されない)。
    const bool imageAreaHovered =
        (mouse.x >= imageMin.x && mouse.x < imageMin.x + imageSize.x &&
         mouse.y >= imageMin.y && mouse.y < imageMin.y + imageSize.y);

    // カメラ操作
    //  ホイール           : ズーム
    //  Alt + LMB ドラッグ : オービット(yaw/pitch)
    //  MMB ドラッグ       : パン(注視点を上下左右へ)
    //  RMB ドラッグ(上下) : ズーム微調整(前=イン / 後=アウト)
    //  Alt + WASD         : カメラ(注視点)移動
    {
        const ImGuiIO& io = ImGui::GetIO();
        const bool rmbHeld = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        const bool mmbHeld = ImGui::IsMouseDown(ImGuiMouseButton_Middle);
        const bool handPan = m_handToolActive && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        // カメラ前方(注視点→シーン奥)の単位ベクトル。
        const float pcp = std::cos(m_camera.pitch);
        const Vector3 viewForward(
            -pcp * std::sin(m_camera.yaw), -std::sin(m_camera.pitch), -pcp * std::cos(m_camera.yaw));

        // F フォーカスの補間中に手動カメラ操作が入ったら、そちらを優先して補間を打ち切る。
        if (m_camFocusActive) {
            const bool manualCam =
                (imageAreaHovered && io.MouseWheel != 0.0f)
                || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)
                || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)
                || (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
                || (handPan && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
                || (io.KeyAlt && (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_S)
                    || ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_D)));
            if (manualCam) {
                m_camFocusActive = false;
            }
        }

        // 指数ズーム。下限 distance に達してさらに寄ると、注視点を前方へ押し込んで
        // ステージの中へ入っていける(Blender 風の walk-through)。
        auto zoomBy = [&](float exponent) {
            exponent = std::clamp(exponent, -8.0f, 8.0f);
            const float want = m_camera.distance * std::pow(0.85f, exponent);
            if (want >= kCameraDistanceMin) {
                m_camera.distance = std::min(want, kCameraDistanceMax);
                return;
            }
            m_camera.distance = kCameraDistanceMin;
            if (exponent > 0.0f) {
                // 1 ノッチ ≒ グリッド 0.7 マス前進。中に入った後もこの経路で移動できる。
                const float step = std::max(40.0f, m_owner.m_buildGridSpacing * 0.7f) * exponent;
                m_camera.target += viewForward * step;
            }
        };

        if (imageAreaHovered || rmbHeld || mmbHeld || handPan || io.KeyAlt) {
            const float wheel = io.MouseWheel;
            if (imageAreaHovered && wheel != 0.0f) {
                zoomBy(wheel);   // 前(+)=イン
            }

            if (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
                const ImVec2 d = io.MouseDelta;
                m_camera.yaw += d.x * 0.01f;
                m_camera.pitch = std::clamp(m_camera.pitch + d.y * 0.01f, -1.45f, 1.45f);
            }

            const float cy = std::cos(m_camera.yaw), sy = std::sin(m_camera.yaw);
            const Vector3 right(cy, 0.0f, -sy);

            // Q(Hand)ツール中はカーソルを手アイコンに。
            if (m_handToolActive && (imageAreaHovered || handPan)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

            // MMB ドラッグ or Q(Hand)ツールの LMB ドラッグ = パン。
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)
                || (handPan && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))) {
                const ImVec2 d = io.MouseDelta;
                // 寄っている時でも動けるよう下限を設ける。
                const float panScale = std::max(m_camera.distance * 0.0016f, 0.25f);
                m_camera.target += right * (d.x * panScale) + Vector3(0.0f, 1.0f, 0.0f) * (d.y * panScale);
            }

            // RMB ドラッグ(上下)でズーム微調整。前(上=負 dy)=イン。
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
                const float dy = io.MouseDelta.y;
                if (dy != 0.0f) {
                    zoomBy(-dy * 0.06f);
                }
            }

            if (io.KeyAlt && !io.WantTextInput) {
                Vector3 flatForward(viewForward.x, 0.0f, viewForward.z);
                const float flatLen = flatForward.Length();
                if (flatLen > 1e-4f) {
                    flatForward = flatForward * (1.0f / flatLen);
                }
                Vector3 move(0.0f, 0.0f, 0.0f);
                if (ImGui::IsKeyDown(ImGuiKey_W)) move += flatForward;
                if (ImGui::IsKeyDown(ImGuiKey_S)) move -= flatForward;
                if (ImGui::IsKeyDown(ImGuiKey_D)) move -= right;
                if (ImGui::IsKeyDown(ImGuiKey_A)) move += right;
                // 寄っている時でも動けるよう下限速度を設ける。
                const float speed = std::max(m_camera.distance * 0.02f, 6.0f);
                m_camera.target += move * speed;
            }
        }
    }

    // 復活地点のギズモ(RespawnZone 選択中のみ)を先に処理する。こちらに触れている/掴んでいる間は
    // 範囲のギズモ・選択・本体ドラッグを反応させない(2つのギズモが重なっても片方だけが動く)。
    // ステージオブジェクトの丸いハンドル(クリックで選択 / ドラッグで移動)を最優先で処理する。
    const bool objectHandleBusy = HandleSceneViewObjectInput(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered);
    DrawAndHandleRespawnPointGizmo(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered && !objectHandleBusy);
    const bool respawnGizmoBusy = m_respawnDrag.active || (m_respawnGizmoHoverHandle >= 0) || objectHandleBusy;

    // ギズモ(描画 + 当たり + ドラッグ)
    DrawAndHandleGizmo(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered && !respawnGizmoBusy);

    // ギズモを掴んでいない時のみ、クリック=選択 / ドラッグ=本体 XZ 移動。
    // Q(Hand)ツール中はパン専用なので選択も本体ドラッグもしない。
    const bool gizmoHovered = (m_gizmoHoverHandle >= 0) || respawnGizmoBusy;
    if (!m_handToolActive && !m_gizmoDrag.active && !gizmoHovered
        && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyAlt) {
        const bool ctrlHeld = ImGui::GetIO().KeyCtrl;
        PickPieceAt(localX, localY, imageSize.x, imageSize.y, view, projection);
        if (ctrlHeld && m_selected) {
            // Ctrl+クリック = 印選択のトグル(グループ化候補)。選択自体は動かさない。
            ToggleMark(PieceId(m_selected));
            m_bodyDragging = false;
        }
        else {
            m_bodyDragging = (m_selected != nullptr);
        }
        m_bodyDragUndoPushed = false;
    }
    if (!m_handToolActive && m_bodyDragging && !m_gizmoDrag.active && !m_respawnDrag.active && m_selected && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) {
        if (!CanEditNow()) {
            if (!m_bodyDragUndoPushed) { GuardEditDuringPlay(); }   // 初回だけ案内、以降はドラッグ無効
            m_bodyDragging = false;
        }
        else {
        if (!m_bodyDragUndoPushed) {
            PushUndo();   // F4: 本体ドラッグ開始時に 1 回だけ
            m_bodyDragUndoPushed = true;
        }
        Vector3 hit;
        if (RayToGroundPlane(localX, localY, imageSize.x, imageSize.y, view, projection,
                m_selected->GetPlacement().position.y, hit)) {
            MoveSelectedBodyTo(hit);
        }
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_bodyDragging = false;
    }

    HandleShortcuts(hovered);

    // 操作早見表とカメラ情報は、ツールバーの「?」が ON の時だけ画像の左上へ半透明で重ねて描く
    // (以前は画像の下に 4 行のフッターとして常時表示し、3D 表示の高さを 136px 削っていた)。
    // 選択状態はツールバーへ移した。
    if (m_showViewHelp) {
        char camLine[160];
        std::snprintf(camLine, sizeof(camLine), "cam dist %.0f  target %.0f/%.0f/%.0f%s",
            m_camera.distance, m_camera.target.x, m_camera.target.y, m_camera.target.z,
            imageAreaHovered ? "  [hover]" : "");
        // 狭い SceneView でも右端で切れないよう、短い行に分けて並べる。
        const char* lines[] = {
            "Q hand/pan  W move  E rotate  R scale  |  ESC cancel drag",
            "Alt+LMB orbit  Alt+WASD  MMB / Q+LMB pan  Wheel / RMB zoom",
            "W: arrows + plane + screen handles   E: rings (Y active)",
            "R: axis cubes + uniform cube   |   Del  Ctrl+D  Ctrl+C/V",
            camLine,
        };
        const int lineCount = static_cast<int>(sizeof(lines) / sizeof(lines[0]));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float lineH = ImGui::GetTextLineHeightWithSpacing();
        const ImVec2 pad(6.0f, 4.0f);
        float maxW = 0.0f;
        for (const char* l : lines) {
            maxW = std::max(maxW, ImGui::CalcTextSize(l).x);
        }
        const ImVec2 boxMin(imageMin.x + 4.0f, imageMin.y + 4.0f);
        const ImVec2 boxMax(boxMin.x + maxW + pad.x * 2.0f,
            boxMin.y + lineH * static_cast<float>(lineCount) + pad.y * 2.0f);
        dl->PushClipRect(imageMin, ImVec2(imageMin.x + imageSize.x, imageMin.y + imageSize.y), true);
        dl->AddRectFilled(boxMin, boxMax, IM_COL32(0, 0, 0, 150), 4.0f);
        for (int i = 0; i < lineCount; ++i) {
            dl->AddText(ImVec2(boxMin.x + pad.x, boxMin.y + pad.y + lineH * static_cast<float>(i)),
                IM_COL32(230, 230, 230, 255), lines[i]);
        }
        dl->PopClipRect();
    }

    ImGui::End();
}

// SceneView / GameView の絵を、透け具合(アルファ)を使わずにそのまま貼る。
// 半透明の物(建築のプレビュー・ガラスの壁など)を描くと絵のアルファが 1 より小さくなり、普通に貼ると
// 後ろの黒い窓が透けて、その所だけ黒っぽく見えていた(2026-11-12 依頼者指摘「プレビューが黒色半透明」)。
namespace
{
void SetOpaqueImageBlend(const ImDrawList*, const ImDrawCmd*)
{
    Renderer::SetBlendState(BS_NONE);
}

void DrawOpaqueImage(ImTextureID texture, const ImVec2& size)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddCallback(SetOpaqueImageBlend, nullptr);
    ImGui::Image(texture, size);
    dl->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}
}

bool StageEditorController::IsGamepadTouchedThisFrame()
{
    const GamepadInput& pad = GamepadInput::GetInstance();
    if (!pad.IsConnected()) {
        return false;
    }
    for (int i = 0; i < static_cast<int>(PadButton::Count); ++i) {
        if (pad.IsTriggered(static_cast<PadButton>(i))) {
            return true;
        }
    }
    // スティックとトリガーはデッドゾーンを引いた後の値なので、少しでも倒していれば触っている。
    constexpr float kTouch = 0.2f;
    return std::abs(pad.GetLeftX()) > kTouch || std::abs(pad.GetLeftY()) > kTouch
        || std::abs(pad.GetRightX()) > kTouch || std::abs(pad.GetRightY()) > kTouch
        || pad.GetLeftTrigger() > kTouch || pad.GetRightTrigger() > kTouch;
}

void StageEditorController::DrawGameViewPanel()
{
    const PanelRect& rect = m_layout.gameView;
    if (rect.w < 1.0f || rect.h < 1.0f) {
        m_gameViewFocused = false;   // 隠れている間はゲーム入力を GameView へ渡さない
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("GameView###StageEditerGameView", nullptr, kPanelFlags);

    // Play を始めた時と、Play 中にコントローラーを触った時は GameView を選ぶ。
    // 選ばれていない間はゲームへ入力を渡さないので、コントローラーだけでは動かせず、
    // マウスで GameView をクリックする必要があった(2026-11-12 依頼者指摘)。文字の入力中・確認の窓の間は奪わない。
    if (m_playing && !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool popupOpen = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        if (!io.WantTextInput && !popupOpen && (m_focusGameViewRequested || IsGamepadTouchedThisFrame())) {
            ImGui::SetWindowFocus();
        }
    }
    m_focusGameViewRequested = false;

    m_gameViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageW = std::max(64, static_cast<int>(avail.x));
    const int imageH = std::max(64, static_cast<int>(avail.y - kGameViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageW), static_cast<float>(imageH));

    const Vector3 eye = CameraManager::GetActiveCameraPosition();
    const Vector3 lookAt = CameraManager::GetActiveCameraLookat();
    const Matrix4x4 view = DirectX::XMMatrixLookAtLH(eye, lookAt, Vector3(0.0f, 1.0f, 0.0f));
    // [修正5] 垂直 FOV は system/camera.cpp と同じ 50 度(Fortnite 参照値)。
    //  アスペクトは GameView パネル自身の縦横比を使っているので、
    //  縦方向の画角＝キャラの写り方は実ゲームと一致する。
    const Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(CameraFov::GetDegrees()));

    EnsureTarget(m_gameTarget, imageW, imageH);
    RenderWorldInto(m_gameTarget, view, projection, 0);

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    if (m_gameTarget.srv) {
        DrawOpaqueImage(reinterpret_cast<ImTextureID>(m_gameTarget.srv.Get()), imageSize);
    }
    else {
        ImGui::Dummy(imageSize);
    }

    // 本編の HUD(タイマー/照準/操作案内/Clear・GameOver)を、この GameView 画像の
    // 矩形へ重ねて描かせる。実描画は GameScene::OnDraw が Play 中に行う。
    // カメラ行列も渡す(編集セルのマウス投影は実画面ではなくこの矩形/射影で行う)。
    m_owner.SetGameUiViewport(imageMin.x, imageMin.y, imageSize.x, imageSize.y);
    m_owner.SetGameViewPickCamera(view, projection);

    // Pause 中はテキストUIを直接ドラッグで動かせる(移動・四隅で拡大縮小・上の丸で回転)。
    HandleTextUiGizmo(imageMin, imageSize);

    // フォーカス案内はツールバーの状態表示へ移した(以前はここに 1 行のフッター、高さ 44px)。

    ImGui::End();
}

void StageEditorController::DrawHierarchyPanel()
{
    const PanelRect& rect = m_layout.hierarchy;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Hierarchy###StageEditerHierarchy", nullptr, kPanelFlags);

    ImGui::Text("%s", StageDisplayName(m_owner.m_currentStageId));
    ImGui::Separator();

    // Hierarchy 外で選択が変わった時、その行を画面内へスクロールする(1 フレームだけ)。
    auto scrollHereIfPending = [&](bool isSelectedRow) {
        if (isSelectedRow && m_hierarchyScrollToSelection) {
            ImGui::SetScrollHereY(0.5f);
        }
    };

    // ピース行の右クリック メニュー(印 / グループ操作)。renamableId != 0 の Plain ピース専用。
    auto pieceContextMenu = [&](int pieceId) {
        if (pieceId == 0) return;
        if (ImGui::BeginPopupContextItem("##pcx")) {
            const bool marked = IsMarked(pieceId);
            if (ImGui::MenuItem(marked ? U8(u8"印を外す") : U8(u8"印を付ける"))) {
                ToggleMark(pieceId);
            }
            const int markCount = static_cast<int>(m_markedIds.size());
            if (ImGui::MenuItem(U8(u8"印を付けたピースをグループ化"), nullptr, false, markCount >= 1)) {
                GroupMarkedPieces();
            }
            if (GroupIdOfPiece(pieceId) != 0) {
                ImGui::Separator();
                if (ImGui::MenuItem(U8(u8"グループから外す"))) {
                    RemovePieceFromGroup(pieceId);
                }
            }
            ImGui::EndPopup();
        }
    };

    // ピース 1 行。renamableId != 0 ならダブルクリックでインライン リネームできる。
    auto pieceRow = [&](BuildingPieceComponent* c, int renamableId, const std::string& name) {
        const bool selectedHere = (c == m_selected) && !m_playerSelected && !m_stageManagerSelected;
        const bool marked = (renamableId != 0) && IsMarked(renamableId);
        ImGui::PushID(c);
        if (marked) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 150, 40, 255));
        if (renamableId != 0 && m_renamingPieceId == renamableId) {
            ImGui::SetNextItemWidth(-1.0f);
            if (m_renameFocusPending) {
                ImGui::SetKeyboardFocusHere();   // 開始フレームだけ。毎フレームやるとフォーカスが外れない
                m_renameFocusPending = false;
            }
            if (ImGui::InputText("##rename", m_renameBuffer, sizeof(m_renameBuffer),
                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                // 空文字なら自動名に戻す。
                if (m_renameBuffer[0] == '\0') {
                    m_pieceNames.erase(renamableId);
                }
                else {
                    m_pieceNames[renamableId] = m_renameBuffer;
                }
                m_renamingPieceId = 0;
                m_hierarchyDirty = true;
            }
            if (ImGui::IsItemDeactivated()) {
                m_renamingPieceId = 0;   // Esc / フォーカス外し
            }
        }
        else {
            char label[96];
            std::snprintf(label, sizeof(label), "%s##row", name.c_str());
            if (ImGui::Selectable(label, selectedHere)) {
                const bool ctrl = ImGui::GetIO().KeyCtrl;
                if (ctrl && renamableId != 0) {
                    ToggleMark(renamableId);   // Ctrl+クリック = 印トグル(選択は動かさない)
                }
                else {
                    m_selected = c;
                    m_selectedGroupId = 0;
                    m_playerSelected = false;
                    m_stageManagerSelected = false;
                }
            }
            scrollHereIfPending(selectedHere);
            if (renamableId != 0 && ImGui::IsItemHovered()
                && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                m_renamingPieceId = renamableId;
                m_renameFocusPending = true;
                std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
            }
            pieceContextMenu(renamableId);
        }
        if (marked) ImGui::PopStyleColor();
        ImGui::PopID();
    };

    ImGui::SeparatorText(U8(u8"シーン"));

    // ステージ全体の設定(制限時間・グリッド・厚み・Spawn/Goal の状態)。
    if (ImGui::Selectable("StageManager##hStageMgr", m_stageManagerSelected)) {
        m_selected = nullptr;
        m_playerSelected = false;
        m_stageManagerSelected = true;
    }
    scrollHereIfPending(m_stageManagerSelected);

    // 特殊オブジェクト(プレイヤー本体 / PlayerSpawn / Goal マーカー)を先頭にまとめて出す。
    // ここで選ぶ / SceneView でクリックする、どちらでも同じ選択状態になる。
    if (m_owner.m_playerObject) {
        if (ImGui::Selectable("Player##hPlayer", m_playerSelected)) {
            m_selected = nullptr;
            m_playerSelected = true;
            m_stageManagerSelected = false;
        }
        scrollHereIfPending(m_playerSelected);
    }
    // 建築(根元判定・置き方・見せる物・置いた建築)。選ぶと Inspector で調整する(GameSceneRootView.cpp の DrawBuildingInspector)。
    if (ImGui::Selectable(U8(u8"建築##hBuilding"), m_buildingSelected)) {
        SelectBuildingInspector();
    }
    ImGui::SetItemTooltip("%s", U8(u8"根元判定・置き方・置き場所/つながり/当たり判定の表示・置いた建築の一覧を、Inspector で調整する"));
    scrollHereIfPending(m_buildingSelected);
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto mit = m_pieceMarkers.find(id);
        if (mit == m_pieceMarkers.end() || mit->second == MarkerKind::None) {
            continue;
        }
        if (mit->second == MarkerKind::Goal) {
            // Goal は「足場」と「ゴールポール(旗)」の1組。どの行を選んでも Goal(足場)を選び、
            // 動かすと旗も付いて来る(SyncGoalFlagToMarker)。
            const bool selectedHere = (r.component == m_selected) && !m_playerSelected && !m_stageManagerSelected;
            ImGui::PushID(r.component);
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow
                | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (selectedHere) flags |= ImGuiTreeNodeFlags_Selected;
            const bool open = ImGui::TreeNodeEx("##goalGroup", flags, "%s", PieceDisplayName(id).c_str());
            const auto selectGoal = [&]() {
                m_selected = r.component;
                m_selectedGroupId = 0;
                m_playerSelected = false;
                m_stageManagerSelected = false;
            };
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                selectGoal();
            }
            scrollHereIfPending(selectedHere);
            if (open) {
                if (ImGui::Selectable(U8(u8"足場##goalBase"), false)) selectGoal();
                if (ImGui::Selectable(U8(u8"ゴールポール(旗)##goalFlag"), false)) selectGoal();
                ImGui::TreePop();
            }
            ImGui::PopID();
            continue;
        }
        pieceRow(r.component, /*renamableId=*/0, PieceDisplayName(id));
    }

    // ステージオブジェクト(Gimmicks / UI / Guide)。
    DrawObjectHierarchy();

    ImGui::SeparatorText(U8(u8"グループ"));

    // --- 印選択の状態 + グループ化ボタン ---
    if (!m_markedIds.empty()) {
        ImGui::TextDisabled("%s%d", U8(u8"印: "), static_cast<int>(m_markedIds.size()));
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"グループ化"))) { GroupMarkedPieces(); }
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"印クリア"))) { ClearMarks(); }
    }
    if (m_groups.empty() && m_markedIds.empty()) {
        ImGui::TextDisabled("%s", U8(u8"(ピースを Ctrl+クリックで印 → 右クリックでグループ化)"));
    }

    // --- グループ(空の親)。ツリーで子ピースを畳める。行を選ぶとギズモがグループへ ---
    for (const SceneGroup& g : m_groups) {
        ImGui::PushID(g.id);
        const bool groupSelected = (m_selectedGroupId == g.id);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow
            | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (groupSelected) flags |= ImGuiTreeNodeFlags_Selected;
        char glabel[96];
        std::snprintf(glabel, sizeof(glabel), "%s (%d)", PieceDisplayName(g.id).c_str(),
            static_cast<int>(g.childIds.size()));
        const bool open = ImGui::TreeNodeEx(glabel, flags);
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            m_selected = nullptr;
            m_playerSelected = false;
            m_stageManagerSelected = false;
            m_selectedGroupId = g.id;
        }
        scrollHereIfPending(groupSelected);
        if (ImGui::BeginPopupContextItem("##gcx")) {
            const int markCount = static_cast<int>(m_markedIds.size());
            if (ImGui::MenuItem(U8(u8"印を付けたピースをこのグループへ"), nullptr, false, markCount >= 1)) {
                // 印を既存グループへ移す = 一旦グループ化してから統合、ではなく直接追加。
                PushUndo();
                m_hierarchyDirty = true;
                for (int mid : m_markedIds) {
                    BuildingPieceComponent* mc = PieceById(mid);
                    if (!mc || mc->GetPlacement().isEditable) continue;
                    for (SceneGroup& gg : m_groups) {
                        gg.childIds.erase(std::remove(gg.childIds.begin(), gg.childIds.end(), mid), gg.childIds.end());
                    }
                    if (SceneGroup* dst = FindGroup(g.id)) dst->childIds.push_back(mid);
                }
                m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
                    [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
                if (SceneGroup* dst = FindGroup(g.id)) RecomputeGroupPivot(*dst);
                ClearMarks();
            }
            if (ImGui::MenuItem(U8(u8"グループを解除"))) {
                UngroupGroup(g.id);
                ImGui::EndPopup();
                ImGui::PopID();
                if (open) ImGui::TreePop();
                continue;
            }
            ImGui::EndPopup();
        }
        if (open) {
            for (int cid : g.childIds) {
                if (BuildingPieceComponent* c = PieceById(cid)) {
                    pieceRow(c, /*renamableId=*/cid, PieceDisplayName(cid));
                }
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    ImGui::SeparatorText(U8(u8"ステージ素材"));

    // --- ステージ素材(Plain 壁/床/階段)でグループに属さないもの。ダブルクリックでリネーム可 ---
    int shown = 0;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
            continue;   // マーカーは上でまとめて出した
        }
        if (GroupIdOfPiece(id) != 0) {
            continue;   // グループの子は上のツリーで出した
        }
        ++shown;
        pieceRow(r.component, /*renamableId=*/id, PieceDisplayName(id));
    }
    if (shown == 0) {
        ImGui::TextDisabled("%s", m_groups.empty()
            ? U8(u8"(ステージ素材なし)") : U8(u8"(全てグループに所属)"));
    }

    // --- 編集ピース(F で穴を開けられる壁/床)。id が安定しないので gridCoord 表示・
    //     リネーム/グループ化は不可。選択のみ ---
    bool editableHeader = false;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.placement.isEditable || !r.component) {
            continue;
        }
        if (!editableHeader) {
            ImGui::SeparatorText(U8(u8"編集ピース"));
            editableHeader = true;
        }
        const char* base = U8(u8"編集ピース");
        switch (r.placement.type) {
        case BuildingType::Wall:   base = U8(u8"編集壁");   break;
        case BuildingType::Floor:  base = U8(u8"編集床");   break;
        case BuildingType::Stairs: base = U8(u8"編集階段"); break;
        default: break;
        }
        const BuildingGridCoord& gc = r.placement.gridCoord;
        char label[96];
        std::snprintf(label, sizeof(label), "%s (%d,%d,%d)##e%p",
            base, gc.x, gc.y, gc.z, static_cast<const void*>(r.component));
        const bool sel = (r.component == m_selected) && !m_playerSelected && !m_stageManagerSelected;
        if (ImGui::Selectable(label, sel)) {
            m_selected = r.component;
            m_playerSelected = false;
            m_stageManagerSelected = false;
        }
        scrollHereIfPending(sel);
    }

    // 今フレームでスクロール要求を消費した(対象行が無くても立てっぱなしにしない)。
    m_hierarchyScrollToSelection = false;

    // Hierarchy で選んだ直後に F でフォーカスできるよう、Hierarchy に触れているかを覚えておく。
    m_hierarchyActive = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
        || ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);

    ImGui::End();
}

// Hierarchy の「建築」を選ぶ(ほかの選択は外す)。
void StageEditorController::SelectBuildingInspector()
{
    m_selected = nullptr;
    m_selectedGroupId = 0;
    m_playerSelected = false;
    m_stageManagerSelected = false;
    ClearObjectSelection();
    m_buildingSelected = true;
}

void StageEditorController::DrawInspectorPanel()
{
    const PanelRect& rect = m_layout.inspector;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Inspector###StageEditerInspector", nullptr, kPanelFlags);

    // 建築を選んでいる時に、ほかの物が選ばれたら建築の選択を外す。
    if (m_buildingSelected && (IsObjectSelected() || m_stageManagerSelected || m_playerSelected || m_selected || m_selectedGroupId != 0)) {
        m_buildingSelected = false;
    }
    m_buildingInspectorShown = false;
    if (m_buildingSelected) {
        ImGui::TextUnformatted(U8(u8"Object : 建築"));
        ImGui::Separator();
        m_owner.DrawBuildingInspector();
        m_buildingInspectorShown = true;
        ImGui::End();
        return;
    }

    // ステージオブジェクト(迫る壁・とげ・テキストUI など)を選んでいる場合。
    if (IsObjectSelected()) {
        DrawObjectInspector();
        ImGui::End();
        return;
    }

    // Hierarchy の "StageManager" を選択している場合は、ステージ全体の設定を出す。
    if (m_stageManagerSelected) {
        DrawStageManagerInspector();
        ImGui::End();
        return;
    }

    // Play 中にプレイヤー本体を選択している場合は、プレイヤーパラメータを出す。
    if (m_playerSelected) {
        ImGui::Text("Object : Player");
        ImGui::Separator();
        m_owner.DrawPlayerParametersEditor();
        ImGui::End();
        return;
    }

    // グループ(空の親)を選択している場合。
    if (m_selectedGroupId != 0) {
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) {
            m_selectedGroupId = 0;
        }
        else {
            char nameBuf[64];
            std::snprintf(nameBuf, sizeof(nameBuf), "%s", PieceDisplayName(g->id).c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText(U8(u8"名前"), nameBuf, sizeof(nameBuf))) {
                if (nameBuf[0] == '\0') m_pieceNames.erase(g->id);
                else m_pieceNames[g->id] = nameBuf;
                m_hierarchyDirty = true;
            }
            ImGui::Text("%s%s", U8(u8"種類    : "), U8(u8"グループ(空の親)"));
            ImGui::Text("Pivot   : %.0f / %.0f / %.0f", g->pivot.x, g->pivot.y, g->pivot.z);
            ImGui::Text("Yaw     : %d", g->yawQuarterTurns);
            ImGui::Text("%s%d", U8(u8"子ピース: "), static_cast<int>(g->childIds.size()));
            ImGui::Separator();
            ImGui::TextDisabled("%s", U8(u8"W 移動 / E 回転 で子ごと動かせます"));
            if (ImGui::Button(U8(u8"ピボットを子の中心へ"), ImVec2(-1, 0))) {
                PushUndo();
                RecomputeGroupPivot(*g);
                m_hierarchyDirty = true;
            }
            if (ImGui::Button(U8(u8"グループを解除"), ImVec2(-1, 0))) {
                UngroupGroup(m_selectedGroupId);
            }
            ImGui::End();
            return;
        }
    }

    if (!m_selected) {
        ImGui::TextDisabled("No piece selected");
        ImGui::End();
        return;
    }

    const BuildingPiecePlacement placement = m_selected->GetPlacement();
    const int id = PieceId(m_selected);
    const bool isMarkerPiece = [&] {
        const auto mit = m_pieceMarkers.find(id);
        return mit != m_pieceMarkers.end() && mit->second != MarkerKind::None;
    }();

    if (id != 0 && !isMarkerPiece && !placement.isEditable) {
        // Plain ピース: 名前を Inspector からも編集できる。
        char nameBuf[64];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", PieceDisplayName(id).c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText(U8(u8"名前"), nameBuf, sizeof(nameBuf))) {
            if (nameBuf[0] == '\0') { m_pieceNames.erase(id); }
            else { m_pieceNames[id] = nameBuf; }
            m_hierarchyDirty = true;
        }
    }
    else if (isMarkerPiece) {
        const auto mit = m_pieceMarkers.find(id);
        ImGui::Text("Object ID : %s (id %d)", MarkerName(mit->second), id);
    }
    else if (placement.isEditable) {
        const BuildingGridCoord& gc = placement.gridCoord;
        ImGui::Text("Object    : %s (%d,%d,%d)", U8(u8"編集ピース"), gc.x, gc.y, gc.z);
    }
    else {
        ImGui::Text("Object ID : %s", PieceDisplayName(id).c_str());
    }
    ImGui::Text("Type      : %s", TypeName(placement.type));
    ImGui::Text("Position  : %.0f / %.0f / %.0f", placement.position.x, placement.position.y, placement.position.z);
    ImGui::Text("Yaw / Size: %d  /  %.0f %.0f %.0f", placement.yawQuarterTurns,
        placement.size.x, placement.size.y, placement.size.z);

    // Play 中(未 Pause)は値の閲覧だけ。編集ウィジェットは出さず、案内ボタンを出す。
    if (!CanEditNow()) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "%s", U8(u8"PLAYING : 編集するには Pause"));
        if (ImGui::Button(U8(u8"Pause して編集する"), ImVec2(-1, 0))) {
            SetEditorPaused(true);
            ShowToast(U8(u8"Pause しました。ギズモ / Palette / 削除が使えます（Resume で再開）"));
        }
        ImGui::End();
        return;
    }

    // Marker(none / PlayerSpawn / Goal / RespawnZone) ... F11 ステージチェック用
    MarkerKind mk = MarkerKind::None;
    {
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end()) mk = mit->second;
        const char* items[] = { "None", "PlayerSpawn", "Goal", "RespawnZone" };
        int cur = static_cast<int>(mk);
        if (ImGui::Combo("Marker", &cur, items, 4)) {
            PushUndo();
            mk = static_cast<MarkerKind>(cur);
            m_pieceMarkers[id] = mk;
            // isMarker/isRespawnZone は実際の判定・保存に使う本体のフラグなので、
            // Marker の選択に合わせて BuildingPiecePlacement 側も更新する。
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.isMarker = (mk != MarkerKind::None);
            p.isRespawnZone = (mk == MarkerKind::RespawnZone);
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "Marker changed");
        }
    }

    if (mk == MarkerKind::RespawnZone) {
        const BuildingPiecePlacement& current = m_selected->GetPlacement();
        float respawn[3] = { current.respawnPoint.x, current.respawnPoint.y, current.respawnPoint.z };
        if (ImGui::DragFloat3("Respawn Point", respawn, 1.0f)) {
            BuildingPiecePlacement p = current;
            p.respawnPoint = Vector3(respawn[0], respawn[1], respawn[2]);
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "");
        }
        if (ImGui::IsItemActivated()) { PushUndo(); }
        ImGui::TextDisabled(U8(u8"チェックポイント: 範囲(下のPosition/Size)に入ると、以後やられた時はこの復活地点から再開"));
        ImGui::TextDisabled(U8(u8"範囲とは独立して動かせます。範囲に入っても死にません"));
        ImGui::TextDisabled(U8(u8"SceneView: 紫の枠=範囲 / 緑の十字と柱=復活地点 (GameViewには出ません)"));
        // 地面(y=0)より下だと SceneView の目印が床に隠れて見えず、復活しても地面へ押し戻される
        // (9/14 依頼者の操作で Y=-344 になっていた)。落下死の高さ(-400)に近いと復活直後にまた死ぬ。
        if (current.respawnPoint.y < -1.0f) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.2f, 1.0f), U8(u8"復活地点が地面より下です (Y=%.0f)"), current.respawnPoint.y);
        }

        // 数値だけでは場所が分からないため、見に行く / 置き直すボタンを添える。
        const auto setRespawnPoint = [&](const Vector3& point) {
            PushUndo();
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.respawnPoint = point;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "Respawn Point");
        };
        // Inspector は幅が狭いので、ボタンは横に並べず1行に1つ(全幅)にする。
        if (ImGui::Button(U8(u8"復活地点へカメラを寄せる"), ImVec2(-1.0f, 0.0f))) {
            FocusCameraOn(m_selected->GetPlacement().respawnPoint);
        }
        if (ImGui::Button(U8(u8"カメラ注視点に置く"), ImVec2(-1.0f, 0.0f))) {
            setRespawnPoint(m_camera.target);
        }
        if (ImGui::Button(U8(u8"範囲の底の中央に戻す"), ImVec2(-1.0f, 0.0f))) {
            const BuildingPiecePlacement& zone = m_selected->GetPlacement();
            setRespawnPoint(Vector3(zone.position.x, zone.position.y - zone.size.y * 0.5f + 8.0f, zone.position.z));
        }
        // 自動では下ろさない(9/14 依頼者と合意)。必要な時だけこのボタンで真下の床/地面の上面へ。
        if (ImGui::Button(U8(u8"真下の床に下ろす"), ImVec2(-1.0f, 0.0f))) {
            if (!DropSelectedRespawnPointToFloor()) {
                AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 復活地点の真下に床が見つかりませんでした。"));
            }
        }
    }
    ImGui::Separator();

    float pos[3] = { placement.position.x, placement.position.y, placement.position.z };
    if (ImGui::DragFloat3("Position", pos, 1.0f)) {
        BuildingPiecePlacement p = placement;
        p.position = Vector3(pos[0], pos[1], pos[2]);
        if (!p.isRespawnZone) {   // リスポーンゾーンは範囲なので補正しない(ApplyPlacement と同じ)
            ClampPlacementToPlatform(p);        // 足場より下は不可
            ResolveFloorStack(p, m_selected);   // 同じ高さの床/足場に重ねない
        }
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "");
        if (p.isEditable) { m_rootCheckDirty = true; }
    }
    if (ImGui::IsItemActivated()) { PushUndo(); }

    int yaw = placement.yawQuarterTurns;
    if (ImGui::SliderInt("Yaw (x90)", &yaw, 0, 3)) {
        const int delta = (((yaw - placement.yawQuarterTurns) % 4) + 4) % 4;
        if (delta != 0) {
            RotateSelected(delta);
        }
    }

    float size[3] = { placement.size.x, placement.size.y, placement.size.z };
    if (ImGui::DragFloat3("Size", size, 1.0f, 4.0f, 4000.0f, "%.0f")) {
        BuildingPiecePlacement p = placement;
        p.size = Vector3(std::max(4.0f, size[0]), std::max(4.0f, size[1]), std::max(4.0f, size[2]));
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "");
    }
    if (ImGui::IsItemActivated()) { PushUndo(); }

    // ステージの壁(Plain Wall)だけ: 半透明(ガラス)の見た目にする(10/4 依頼者指定: ステージの外周の壁)。
    if (placement.type == BuildingType::Wall && !placement.isEditable && !isMarkerPiece) {
        bool glass = placement.isGlass;
        if (ImGui::Checkbox(U8(u8"半透明（ガラス）"), &glass)) {
            PushUndo();
            BuildingPiecePlacement p = placement;
            p.isGlass = glass;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", glass ? "Glass on" : "Glass off");
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", U8(u8"見た目だけ半透明にする。当たり判定・動く壁が止まる・建築の判定は普通の壁と同じ。\n向こうが見えるが通れない壁(ステージの外周など)に使う。影は落とさない。"));
        }
    }

    // ステージの壁・床だけ: 砲台の弾で壊れる印(docs/砲台_仕様書.md §3)。
    if ((placement.type == BuildingType::Wall || placement.type == BuildingType::Floor) && !isMarkerPiece) {
        bool breakable = placement.isBreakable;
        if (ImGui::Checkbox(U8(u8"弾で壊れる (Breakable)"), &breakable)) {
            PushUndo();
            BuildingPiecePlacement p = placement;
            p.isBreakable = breakable;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", breakable ? "Breakable on" : "Breakable off");
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", U8(u8"砲台の弾が何発か当たると壊れる(何発かは砲台の Hits)。\n印の無いステージのピースは壊れない。壊れた物は、やり直し・Stop で元に戻る。"));
        }
    }

    ImGui::Separator();
    if (ImGui::Button("Snap To Grid")) {
        PushUndo();
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ
        BuildingPiecePlacement p = placement;
        const int lvl = std::max(0, static_cast<int>(std::lround(p.position.y / rise - 0.5f)));
        if (p.type == BuildingType::Wall) {
            // 壁は「線に乗る軸 + セル中心軸 + 階の中央」の正しいスロットへ。
            BuildingGridCoord wc = m_owner.WorldPositionToGridCoord(p.position, lvl, p.yawQuarterTurns);
            p.gridCoord = wc;
            p.position = m_owner.GridCoordToWallWorldPosition(wc, p.yawQuarterTurns);
        }
        else if (p.type == BuildingType::Stairs) {
            p.position.x = (std::floor(p.position.x / g) + 0.5f) * g;
            p.position.z = (std::floor(p.position.z / g) + 0.5f) * g;
            p.position.y = static_cast<float>(lvl) * rise + rise * 0.5f;
        }
        else {
            p.position.x = std::round(p.position.x / g) * g;
            p.position.z = std::round(p.position.z / g) * g;
        }
        ClampPlacementToPlatform(p);
        ResolveFloorStack(p, m_selected);
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "Snap To Grid");
        if (p.isEditable) { m_rootCheckDirty = true; }
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete")) { DeleteSelected(); }
    ImGui::SameLine();
    if (ImGui::Button("Duplicate")) { DuplicateSelected(); }

    ImGui::End();
}

// Hierarchy の "StageManager" 選択時: ステージ全体の設定をまとめて出す。
//  ステージ全体の設定(制限時間) と PlayerSpawn / Goal の状態をまとめて出す。
void StageEditorController::DrawStageManagerInspector()
{
    ImGui::Text("Object : StageManager");
    ImGui::TextDisabled("%s", StageDisplayName(m_owner.m_currentStageId));
    ImGui::Separator();

    // ---- 制限時間(タイマー) ----
    ImGui::SeparatorText("Timer");
    // OFF(既定)の間はタイマーを表示も計算もしない(ライフ制のみ)。切り替えたらすぐ保存する。
    const bool timerToggled = ImGui::Checkbox(U8(u8"タイマーを使う"), &m_owner.m_stageTimerEnabled);
    float timeLimit = m_owner.m_stageTimeLimitSeconds;
    if (ImGui::DragFloat("Time Limit (s)", &timeLimit, 0.5f, 1.0f, 300.0f, "%.0f")) {
        m_owner.m_stageTimeLimitSeconds = std::clamp(timeLimit, 1.0f, 300.0f);
    }
    const bool timeCommitted = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::TextDisabled("%s", U8(u8"Play / ReStart で反映"));
    if (ImGui::Button("ReStart Stage")) {
        m_owner.RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Settings") || timeCommitted || timerToggled) {
        m_owner.SaveDebugSettings();
    }

    // ---- カメラ演出(ギミックフォーカスカメラ)。資料の Before/After 撮影用。切り替えたらすぐ保存する ----
    ImGui::SeparatorText(U8(u8"カメラ演出"));
    if (ImGui::Checkbox(U8(u8"ギミックフォーカスカメラを使う"), &m_owner.m_cameraCueEnabled)) {
        m_owner.SaveDebugSettings();
    }
    ImGui::SetItemTooltip("%s", U8(u8"OFF にすると CAM_INTRO / CAM_BRACE などのカメラ演出が再生されなくなります。\n"
                                      u8"ステージのファイルは変わりません。撮影が終わったら ON に戻してください。"));

    // ---- ライフ制(既定3。0でゲームオーバー) ----
    ImGui::SeparatorText("Lives");
    int lifeStock = m_owner.m_lifeStock;
    if (ImGui::DragInt("Life Stock", &lifeStock, 0.1f, 1, 9)) {
        m_owner.m_lifeStock = std::clamp(lifeStock, 1, 9);
    }
    const bool lifeStockCommitted = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine();
    ImGui::TextDisabled("(Now: %d)", m_owner.m_livesRemaining);
    ImGui::TextDisabled("%s", U8(u8"Play / ReStart で反映"));
    if (ImGui::Button("ReStart Stage##Lives")) {
        m_owner.RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Settings##Lives") || lifeStockCommitted) {
        m_owner.SaveDebugSettings();
    }
    // 資料の Before/After 撮影用。OFF でやられた時の死因表示と待ち時間を無くす(従来どおり即座に戻る。保存しない)。
    ImGui::Checkbox(U8(u8"死因表示 / 待ち時間 (Before-After 撮影用)"), &m_owner.m_deathFeedbackEnabled);
    // やられた時の ② の形(D2。11/09 依頼者が「その場で点滅」に決定。Apply To Stage で設定値と一緒に保存する)。
    ImGui::Combo(U8(u8"やられた時の形"), &m_owner.m_deathHopStyle,
        U8(u8"跳ねて落ちる\0その場で点滅\0低く短く跳ねる\0"));

    // ---- 建築の上限(このステージの objects の BUILD_LIMIT。Apply To Stage で保存。2026-11-11 依頼者確定) ----
    ImGui::SeparatorText(U8(u8"建築の上限"));
    {
        int buildLimit = m_owner.m_stageObjects.buildLimit;
        const char* tip = U8(u8"このステージで建てられる数(壁・床・階段の合計)。0 は上限なし。\n"
                             u8"今残っている自分の建築の数で数えるので、壊した・壊された・崩れた分は戻ります。\n"
                             u8"建築バーの上に「あと ○ 個」と出ます。Apply To Stage で保存します。");
        if (ImGui::SliderInt(U8(u8"建てられる数##BuildLimitSlider"), &buildLimit, 0, 64, buildLimit == 0 ? U8(u8"なし") : "%d")) {
            m_owner.m_stageObjects.buildLimit = std::clamp(buildLimit, 0, 64);
        }
        ImGui::SetItemTooltip("%s", tip);
        buildLimit = m_owner.m_stageObjects.buildLimit;
        if (ImGui::InputInt(U8(u8"直接入力##BuildLimitInput"), &buildLimit)) {
            m_owner.m_stageObjects.buildLimit = std::clamp(buildLimit, 0, 64);
        }
        ImGui::SetItemTooltip("%s", tip);
    }

    // ---- PlayerSpawn / Goal マーカーの状態 ----
    ImGui::SeparatorText("Markers");
    const BuildingPieceComponent* spawnPiece = nullptr;
    const BuildingPieceComponent* goalPiece = nullptr;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component) continue;
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit == m_pieceMarkers.end()) continue;
        if (mit->second == MarkerKind::PlayerSpawn) spawnPiece = r.component;
        else if (mit->second == MarkerKind::Goal) goalPiece = r.component;
    }
    ImGui::Text("PlayerSpawn : %s", spawnPiece ? "placed" : "MISSING");
    if (spawnPiece) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Select##spawn")) {
            m_selected = const_cast<BuildingPieceComponent*>(spawnPiece);
            m_playerSelected = false;
            m_stageManagerSelected = false;
            FocusCameraOn(spawnPiece->GetPlacement().position);
        }
    }
    else if (ImGui::SmallButton("Add PlayerSpawn")) {
        if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::PlayerSpawn);
    }
    ImGui::Text("Goal        : %s", goalPiece ? "placed" : "MISSING");
    if (goalPiece) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Select##goal")) {
            m_selected = const_cast<BuildingPieceComponent*>(goalPiece);
            m_playerSelected = false;
            m_stageManagerSelected = false;
            FocusCameraOn(goalPiece->GetPlacement().position);
        }
    }
    else if (ImGui::SmallButton("Add Goal")) {
        if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::Goal);
    }
}

void StageEditorController::DrawPalettePanel()
{
    const PanelRect& rect = m_layout.palette;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Object / Asset Palette###StageEditerPalette", nullptr, kPanelFlags);

    ImGui::TextDisabled("Add at camera focus:");
    if (m_playing && !m_editorPaused) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "%s", U8(u8"PLAYING : 追加するには Pause"));
    }
    ImGui::SeparatorText("Stage");
    if (ImGui::Button("Plain Wall", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Wall); }
    if (ImGui::Button("Plain Floor", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Floor); }
    if (ImGui::Button("Plain Stairs", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Stairs); }
    ImGui::SeparatorText(U8(u8"編集可能 (Play中に F で編集)"));
    if (ImGui::Button("Editable Wall", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Wall, true); }
    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", U8(u8"Play 中に F キーで 3x3 の穴を開けられる壁")); }
    if (ImGui::Button("Editable Floor", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Floor, true); }
    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", U8(u8"Play 中に F キーで編集できる床")); }

    DrawObjectPalette();

    ImGui::SeparatorText("Marker");
    if (ImGui::Button("PlayerSpawn", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::PlayerSpawn); }
    if (ImGui::Button("Goal", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::Goal); }
    if (ImGui::Button("RespawnZone", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::RespawnZone); }

    ImGui::End();
}

void StageEditorController::DrawConsolePanel()
{
    const PanelRect& rect = m_layout.console;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }   // 最大化中は Console を描かない
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Console / Debug###StageEditerConsole", nullptr, kPanelFlags);

    ImGui::BeginDisabled(m_playing);
    if (ImGui::SmallButton("Run Stage Check")) {
        ExecuteStageCheck();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) {
        m_console.clear();
    }
    ImGui::Separator();

    // ステージチェック結果(クリックで対象ピースを選択 + カメラ Focus)。
    if (m_stageCheckRun) {
        ImGui::TextDisabled("Stage Check: %d issue(s)", static_cast<int>(m_lastIssues.size()));
        for (std::size_t i = 0; i < m_lastIssues.size(); ++i) {
            const StageIssue& issue = m_lastIssues[i];
            ImVec4 col = (issue.level == StageIssue::Level::Error)
                ? ImVec4(1.0f, 0.42f, 0.42f, 1.0f)
                : (issue.level == StageIssue::Level::Warning)
                    ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f)
                    : ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            char label[192];
            std::snprintf(label, sizeof(label), "[!] %s##issue%zu", issue.message.c_str(), i);
            if (ImGui::Selectable(label)) {
                SelectAndFocusIssue(static_cast<int>(i));
            }
            ImGui::PopStyleColor();
            if (!issue.suggestedFix.empty()) {
                ImGui::SameLine();
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton("Fix")) {
                    ApplyStageCheckFix(static_cast<int>(i));
                }
                ImGui::PopID();
                ImGui::SameLine();
                ImGui::TextDisabled("(%s)", issue.suggestedFix.c_str());
            }
        }
        ImGui::Separator();
    }

    for (const ConsoleLine& line : m_console) {
        ImVec4 col = (line.level == StageIssue::Level::Error)
            ? ImVec4(1.0f, 0.42f, 0.42f, 1.0f)
            : (line.level == StageIssue::Level::Warning)
                ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f)
                : ImVec4(0.82f, 0.82f, 0.82f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextWrapped("%s", line.text.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::End();
}

void StageEditorController::DrawApplyModal()
{
    if (m_applyModalOpen) {
        ImGui::OpenPopup(U8(u8"ステージ本体へ反映###ApplyToStageConfirm"));
        if (!m_applyRowsBuilt) {
            BuildApplyRows();
            m_applyRowsBuilt = true;
        }
    }

    ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(U8(u8"ステージ本体へ反映###ApplyToStageConfirm"), &m_applyModalOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("%s", U8(u8"実行中シーンの編集を Edit Scene（StageLayout.txt）へ書き込みます。チェックした変更のみが対象です。"));
        ImGui::Separator();
        ImGui::Text(U8(u8"対象ステージ : %s"), StageDisplayName(m_owner.m_currentStageId));
        ImGui::Text(U8(u8"ピース変更数 : %d"), static_cast<int>(m_applyRows.size()));
        ImGui::Text(U8(u8"グループ / 名前 : %s"),
            m_hierarchyDirty ? U8(u8"変更あり(StageLayout.hierarchy.txt へ保存)") : U8(u8"変更なし"));
        if (m_owner.PersistsEditablePieces()) {
            const std::string label = std::string(U8(u8"編集できるピース(")) + std::to_string(CountPersistableEditablePieces())
                + U8(u8" 個)も保存する##applyEditable");
            ImGui::Checkbox(label.c_str(), &m_applyIncludeEditable);
            ImGui::SetItemTooltip("%s", U8(u8"F で穴を開けられる壁/床。Play 中に建てた壁と開けた穴は保存しない"));
        }
        if (m_owner.UsesStageObjects()) {
            const std::string label = std::string(U8(u8"ステージオブジェクト(動く壁・とげ・テキストUI など)を保存する")) + (IsObjectsDirty() ? U8(u8"  [変更あり]") : "") + "##applyObjects";
            ImGui::Checkbox(label.c_str(), &m_applyIncludeObjects);
            ImGui::SetItemTooltip("%s", U8(u8"<レイアウト名>.objects.txt へ書く。スタート/ゴールのマーカーの位置もここへ保存する"));
            // 何が変わったかを、Hierarchy / Inspector の名前で出す(2026-11-16 依頼者「建築の上限を上げても出ていない」)。
            for (const std::string& line : GetUnsavedObjectLines()) {
                ImGui::BulletText("%s", line.c_str());
            }
        }
        {
            // キャラ・カメラなどの設定値も、ステージと一緒にここで保存する(2026-11-04 依頼者指定)。
            const std::vector<std::string> settingLines = m_owner.GetUnsavedDebugSettingLines();
            const std::string label = std::string(U8(u8"キャラ・カメラなどの設定値を保存する"))
                + (settingLines.empty() ? "" : U8(u8"  [変更あり]")) + "##applySettings";
            ImGui::Checkbox(label.c_str(), &m_applyIncludeSettings);
            ImGui::SetItemTooltip("%s", U8(u8"Inspector の Player で変えた値を GameSceneDebugSettings.txt へ書く(全ステージ共通)"));
            for (const std::string& line : settingLines) {
                ImGui::BulletText("%s", line.c_str());
            }
        }
        if (ImGui::SmallButton("Select All")) { for (auto& r : m_applyRows) r.checked = true; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Select None")) { for (auto& r : m_applyRows) r.checked = false; }
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"全体を Focus"))) { FocusCameraOnApplyRows(); }
        ImGui::TextDisabled("%s", U8(u8"※ この Window を開いている間、保存対象は SceneView で赤枠表示されます。"));
        ImGui::Separator();

        if (m_applyRows.empty()) {
            // ピース以外(グループ・ステージオブジェクト・設定値)だけが変わった時は「何も無い」と言わない。
            const bool objectsDirty = m_owner.UsesStageObjects() && IsObjectsDirty();
            const bool settingsDirty = !m_owner.GetUnsavedDebugSettingLines().empty();
            ImGui::TextDisabled("%s", (m_hierarchyDirty || objectsDirty || settingsDirty)
                ? U8(u8"ピースの座標変更はありません(上のチェックした物だけ保存されます)。")
                : U8(u8"反映できる編集はありません。"));
        }

        ImGui::BeginChild("##applyrows", ImVec2(540.0f, std::min(360.0f, 40.0f + m_applyRows.size() * 96.0f)), true);
        for (std::size_t i = 0; i < m_applyRows.size(); ++i) {
            ApplyRow& row = m_applyRows[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Checkbox("##chk", &row.checked);
            ImGui::SameLine();
            ImGui::TextUnformatted(row.label.c_str());

            if (row.type == ChangeType::Modified) {
                if (row.posChanged) {
                    ImGui::BulletText("Position");
                    ImGui::Text("   Before %.1f / %.1f / %.1f", row.before.position.x, row.before.position.y, row.before.position.z);
                    ImGui::Text("   After  %.1f / %.1f / %.1f", row.after.position.x, row.after.position.y, row.after.position.z);
                    ImGui::Text("   Delta  %+.1f / %+.1f / %+.1f",
                        row.after.position.x - row.before.position.x,
                        row.after.position.y - row.before.position.y,
                        row.after.position.z - row.before.position.z);
                }
                if (row.yawChanged) {
                    ImGui::BulletText("Rotation  Before yaw %d  ->  After yaw %d", row.before.yawQuarterTurns, row.after.yawQuarterTurns);
                }
                if (row.sizeChanged) {
                    ImGui::BulletText("Scale");
                    ImGui::Text("   Before %.0f / %.0f / %.0f", row.before.size.x, row.before.size.y, row.before.size.z);
                    ImGui::Text("   After  %.0f / %.0f / %.0f", row.after.size.x, row.after.size.y, row.after.size.z);
                }
            }
            else if (row.type == ChangeType::Added) {
                ImGui::BulletText("Position %.1f / %.1f / %.1f  yaw %d  size %.0f/%.0f/%.0f",
                    row.after.position.x, row.after.position.y, row.after.position.z, row.after.yawQuarterTurns,
                    row.after.size.x, row.after.size.y, row.after.size.z);
            }
            else {
                ImGui::BulletText(U8(u8"削除時の値: %.1f / %.1f / %.1f  yaw %d"),
                    row.before.position.x, row.before.position.y, row.before.position.z, row.before.yawQuarterTurns);
            }
            if (!row.source.empty()) ImGui::Text(U8(u8"   要因 : %s"), row.source.c_str());
            if (!row.reason.empty()) ImGui::Text(U8(u8"   理由 : %s"), row.reason.c_str());

            ImGui::SameLine();
            if (ImGui::SmallButton("Focus")) {
                const Vector3 t = (row.type == ChangeType::Deleted) ? row.before.position : row.after.position;
                FocusCameraOn(t);
            }
            ImGui::Separator();
            ImGui::PopID();
        }
        ImGui::EndChild();

        if (ImGui::Button("Apply To Stage", ImVec2(150.0f, 0.0f))) {
            ConfirmApply();
            m_applyModalOpen = false;
            m_applyRowsBuilt = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            AddLog("[StageEditer] Apply canceled. StageLayout.txt was not changed.");
            m_applyModalOpen = false;
            m_applyRowsBuilt = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// =============================================================
//  その他
// =============================================================

