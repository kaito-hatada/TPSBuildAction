// -----------------------------
//  ImGui のデバッグウィンドウ(Debug/Develop 限定)。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/FramePacing.h"

using namespace GameSceneInternal;

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

// -----------------------------
//  GameScene用DebugUIを描画する。
// -----------------------------
void GameScene::DrawDebugWindow()
{
    // GameSceneの最小状態を確認するためのDebugUI。
    ImGui::Begin("\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE3\x82\xB7\xE3\x83\xBC\xE3\x83\xB3");
    ImGui::Text("GameObject\xE6\x95\xB0: %d", static_cast<int>(GetGameObjectCount()));
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC: %s", m_playerObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2: %s", m_groundObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2\xE6\x8E\xA5\xE5\x9C\xB0: %s",
        (m_playerGroundCollisionComponent && m_playerGroundCollisionComponent->IsGrounded()) ? "ON" : "OFF");
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        ImGui::Text("Player Pos: %.1f, %.1f, %.1f",
            playerPosition.x,
            playerPosition.y,
            playerPosition.z);
    }
    ImGui::Text("Building Collision: %s",
        (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
    const char* gameStateNames[] = { "Title", "Playing", "Clear", "GameOver" };
    ImGui::Text("Stage: %s", GetCurrentStageDebugName());
    ImGui::Text("Goal: %s / Time Limit: %s",
        DoesCurrentStageUseGoal() ? "ON" : "OFF",
        DoesCurrentStageUseTimeLimit() ? "ON" : "OFF");
    ImGui::Text("Game State: %s", gameStateNames[static_cast<int>(m_gameState)]);
    ImGui::Text("Live Grid Size: %.1f / Wall Thickness: %.1f", m_buildGridSpacing, m_wallThickness);
    ImGui::Text("Player Collision Height: %.1f / Doorway(Live): %.1f",
        m_playerCollisionHeight,
        m_buildGridSpacing * 7.0f / 12.0f);
    if (ImGui::Checkbox("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE8\xA1\xA8\xE7\xA4\xBA", &m_isBuildGridVisible)) {
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        }
    }
    ImGui::Text("Animation State: %s",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentStateName() : "None");
    ImGui::Text("Animation Ready: %s",
        (m_playerAnimationComponent && m_playerAnimationComponent->IsAnimationReady()) ? "ON" : "OFF");
    ImGui::Text("Animation Clips: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetLoadedClipCount() : 0);
    ImGui::Text("Skin Vertices: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetSkinnedVertexCount() : 0);
    ImGui::Text("\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD" "Camera: %s", CameraManager::GetActiveCameraName().c_str());
    if (ImGui::Button("Save Debug Values")) {
        SaveDebugSettings();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Debug Values")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
        }
    }
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("DebugFreeCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif
    if (ImGui::Button("Test Loading -> GameScene")) {
        // LoadingSceneを経由したGameScene再生成を検証する。
        LoadingScene::RequestSceneChangeWithLoading("GameScene");
    }
    // チュートリアルの記録を消して「初めて遊ぶ状態」に戻す(審査会で次の人に遊んでもらう時用)。
    ImGui::Text("%s: %s", reinterpret_cast<const char*>(u8"チュートリアル通しクリア"),
        PlayerProgress::IsTutorialCompleted() ? "ON" : "OFF");
    if (ImGui::Button(reinterpret_cast<const char*>(u8"チュートリアルの記録を消す"))) {
        PlayerProgress::Reset();
    }
    ImGui::SetItemTooltip("%s", reinterpret_cast<const char*>(
        u8"ステージセレクトでチュートリアル2・3 を選べない状態(初めて遊ぶ状態)に戻します"));

    if (ImGui::CollapsingHeader("Shadow")) {
        ShadowMap::Settings& shadow = ShadowMap::GetSettings();
        ImGui::Checkbox("Enabled##Shadow", &shadow.enabled);

        int mapSizeIndex = (shadow.mapSize >= 4096) ? 2 : (shadow.mapSize >= 2048) ? 1 : 0;
        const char* mapSizeLabels[] = { "1024", "2048", "4096" };
        if (ImGui::Combo("Map Size##Shadow", &mapSizeIndex, mapSizeLabels, 3)) {
            shadow.mapSize = (mapSizeIndex == 2) ? 4096 : (mapSizeIndex == 1) ? 2048 : 1024;
        }

        ImGui::SliderFloat("Half Extent##Shadow", &shadow.halfExtent, 100.0f, 3000.0f);
        ImGui::SliderFloat("Depth Bias##Shadow", &shadow.depthBias, 0.0f, 0.01f, "%.5f");
        ImGui::SliderFloat("Slope Bias##Shadow", &shadow.slopeBias, 0.0f, 10.0f);
        ImGui::SliderFloat("Normal Offset##Shadow", &shadow.normalOffset, 0.0f, 10.0f);
        ImGui::SliderFloat("Strength##Shadow", &shadow.strength, 0.0f, 1.0f);
        ImGui::SliderFloat("Edge Fade##Shadow", &shadow.edgeFade, 0.0f, 1.0f);

        if (ShadowMap::GetSRV()) {
            ImGui::Text("Shadow Map Preview:");
            ImGui::Image(reinterpret_cast<ImTextureID>(ShadowMap::GetSRV()), ImVec2(200.0f, 200.0f));
        }

        if (ImGui::Button("Save##Shadow")) {
            SaveDebugSettings();
        }
    }

    ImGui::End();
}

void GameScene::DrawPlayerInformationWindow()
{
    ImGui::Begin("Player Information");
    DrawPlayerParametersEditor();
    ImGui::End();
}
#endif // GAME_ENABLE_DEBUG_UI (Player Information ウィンドウは Debug/Develop 限定)

// -----------------------------
//  プレイヤーのデバッグ調整 UI 本体。Begin/End は呼び出し側で行う。
//  Player Information ウィンドウ(Debug 限定)と StageEditer の Inspector
//  (全構成でコンパイル)で共用するため、この関数はガード外に置く。
// -----------------------------
namespace
{
// ImGui のラベルは英語のままにして、説明だけ日本語のツールチップで出す
// (9/18 依頼者指定「英語で何が書いてあるか分からない」)。
// ソースは UTF-8 BOM 付きなので u8"" を char* として渡す。
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

// 直前に描いた項目にマウスを載せている間、日本語の説明を出す。
void ItemTooltipJa(const char8_t* text)
{
    if (!ImGui::IsItemHovered()) {
        return;
    }
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
    ImGui::TextUnformatted(U8(text));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// 見出し + スライダー + 直接入力の3つに同じ説明を付ける時に使う。
void LabelWithTooltipJa(const char* label, const char8_t* text)
{
    ImGui::TextUnformatted(label);
    ItemTooltipJa(text);
}
}

void GameScene::DrawPlayerParametersEditor()
{
    if (!m_playerObject) {
        ImGui::Text("Player: None");
        return;
    }

    TransformComponent& transform = m_playerObject->GetTransform();

    // ツールチップに気づいてもらえないと意味がないので、入口に一行だけ出しておく。
    ImGui::TextDisabled(U8(u8"? 項目にマウスを載せると日本語の説明が出ます"));
    DrawFortniteTrialSection();

    // 調整用の値は「項目名」「スライダー」「直接入力」の3行で出す(Collision 欄と同じ形)。
    const auto sliderAndInputRow = [](const char* label, float* value, float minValue, float maxValue,
        const char* format, float step, float stepFast, const char8_t* tip) {
        LabelWithTooltipJa(label, tip);
        const std::string sliderId = std::string("##") + label + "Slider";
        const std::string inputId = std::string("##") + label + "Input";
        bool edited = ImGui::SliderFloat(sliderId.c_str(), value, minValue, maxValue, format);
        ItemTooltipJa(tip);
        edited |= ImGui::InputFloat(inputId.c_str(), value, step, stepFast, format);
        ItemTooltipJa(tip);
        return edited;
    };

    if (ImGui::CollapsingHeader("PRS", ImGuiTreeNodeFlags_DefaultOpen)) {
        Vector3 position = transform.GetPosition();
        Vector3 rotation = transform.GetRotation();
        Vector3 scale = transform.GetScale();

        float rotationValues[3] = {
            RadiansToDegrees(rotation.x),
            RadiansToDegrees(rotation.y),
            RadiansToDegrees(rotation.z)
        };

        constexpr const char8_t* kPositionTip = u8"キャラの座標。Y は足元の高さ。";
        constexpr const char8_t* kRotationTip = u8"キャラの向き(度)。";
        constexpr const char8_t* kScaleTip = u8"モデルの表示倍率。当たり判定の大きさは Collision 欄で別に決まる。";
        bool positionChanged = false;
        positionChanged |= sliderAndInputRow("Position X", &position.x, -5000.0f, 5000.0f, "%.2f", 1.0f, 10.0f, kPositionTip);
        positionChanged |= sliderAndInputRow("Position Y", &position.y, -5000.0f, 5000.0f, "%.2f", 1.0f, 10.0f, kPositionTip);
        positionChanged |= sliderAndInputRow("Position Z", &position.z, -5000.0f, 5000.0f, "%.2f", 1.0f, 10.0f, kPositionTip);
        if (positionChanged) {
            transform.SetPosition(position);
        }
        bool rotationChanged = false;
        rotationChanged |= sliderAndInputRow("Rotation X", &rotationValues[0], -360.0f, 360.0f, "%.1f", 1.0f, 15.0f, kRotationTip);
        rotationChanged |= sliderAndInputRow("Rotation Y", &rotationValues[1], -360.0f, 360.0f, "%.1f", 1.0f, 15.0f, kRotationTip);
        rotationChanged |= sliderAndInputRow("Rotation Z", &rotationValues[2], -360.0f, 360.0f, "%.1f", 1.0f, 15.0f, kRotationTip);
        if (rotationChanged) {
            transform.SetRotation(Vector3(
                DegreesToRadians(rotationValues[0]),
                DegreesToRadians(rotationValues[1]),
                DegreesToRadians(rotationValues[2])));
        }
        bool scaleChanged = false;
        scaleChanged |= sliderAndInputRow("Scale X", &scale.x, 0.01f, 100.0f, "%.2f", 0.1f, 1.0f, kScaleTip);
        scaleChanged |= sliderAndInputRow("Scale Y", &scale.y, 0.01f, 100.0f, "%.2f", 0.1f, 1.0f, kScaleTip);
        scaleChanged |= sliderAndInputRow("Scale Z", &scale.z, 0.01f, 100.0f, "%.2f", 0.1f, 1.0f, kScaleTip);
        if (scaleChanged) {
            transform.SetScale(Vector3(
                std::clamp(scale.x, 0.01f, 100.0f),
                std::clamp(scale.y, 0.01f, 100.0f),
                std::clamp(scale.z, 0.01f, 100.0f)));
        }

        if (ImGui::Button("Save PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->SaveCurrentTransformToFile();
        }
        ItemTooltipJa(u8"今の 位置 / 回転 / 大きさ を PlayerPRSSettings.txt に保存する。");
        ImGui::SameLine();
        if (ImGui::Button("Load PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->LoadTransformFromFileIfExists();
        }
        ItemTooltipJa(u8"保存してある 位置 / 回転 / 大きさ を読み込む。");
        ImGui::SameLine();
        if (ImGui::Button("Reset PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->ResetTransformToInitialValue();
        }
        ItemTooltipJa(u8"位置 / 回転 / 大きさ を初期値へ戻す。");
    }

    if (ImGui::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= sliderAndInputRow("Move Speed", &m_playerMoveSpeed, 1.0f, 600.0f, "%.1f", 1.0f, 10.0f,
            u8"歩く速さ(1 秒あたりの移動量)。");
        changed |= sliderAndInputRow("Sprint Speed", &m_playerSprintSpeed, 1.0f, 900.0f, "%.1f", 1.0f, 10.0f,
            u8"ダッシュ(Shift)中の速さ。歩く速さより遅くはできない。");
        changed |= sliderAndInputRow("Side Speed Scale", &m_playerSideSpeedScale, 0.1f, 1.0f, "%.2f", 0.05f, 0.1f,
            u8"横(A / D)へ動く時に、歩きとダッシュの速さへ掛ける倍率。斜めは割合に応じて変わる。");
        changed |= sliderAndInputRow("Back Speed Scale", &m_playerBackSpeedScale, 0.1f, 1.0f, "%.2f", 0.05f, 0.1f,
            u8"後ろ(S)へ動く時に、歩きとダッシュの速さへ掛ける倍率。斜めは割合に応じて変わる。");
        changed |= sliderAndInputRow("Walk Stop Seconds", &m_playerWalkStopSeconds, 0.0f, 0.3f, "%.3f", 0.005f, 0.05f,
            u8"歩いている時に移動キーを離してから止まるまでの秒数。0 ですぐ止まる。");
        changed |= sliderAndInputRow("Dash Stop Seconds", &m_playerDashStopSeconds, 0.0f, 0.3f, "%.3f", 0.005f, 0.05f,
            u8"ダッシュ中に移動キーを離してから止まるまでの秒数。長いと床の端から滑り落ちやすくなる。");
        changed |= sliderAndInputRow("Dash Ramp Seconds", &m_playerDashRampSeconds, 0.0f, 1.0f, "%.3f", 0.01f, 0.05f,
            u8"ダッシュを始めてから全速になるまでの秒数(走り出しの立ち上がり)。歩きの速さから上がる。0 ですぐ全速。Fortnite は約 0.35 秒。");
        changed |= sliderAndInputRow("Yaw Follow Deadzone", &m_playerYawFollowDeadzoneDegrees, 0.0f, 180.0f, "%.1f", 1.0f, 15.0f,
            u8"カメラの向きと移動方向の角度差(度)がこの範囲の間は、キャラの向きを変えない「遊び」。"
            u8"大きくするほど、細かい方向転換でキャラが向き直らなくなる。");
        changed |= sliderAndInputRow("Yaw Follow Turn Speed", &m_playerYawFollowTurnSpeedDegrees, 30.0f, 1440.0f, "%.1f", 10.0f, 60.0f,
            u8"遊びを超えた時に、キャラが目標の向きへ回る速さ(1 秒あたりの角度)。");
        if (changed) {
            m_playerYawFollowDeadzoneDegrees = std::clamp(m_playerYawFollowDeadzoneDegrees, 0.0f, 180.0f);
            m_playerYawFollowTurnSpeedDegrees = std::clamp(m_playerYawFollowTurnSpeedDegrees, 30.0f, 1440.0f);
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Build", ImGuiTreeNodeFlags_DefaultOpen)) {
        // 建築のボタンの長押しで置く(2026-11-19。設定の「ゲーム」タブでオンの時)。
        if (sliderAndInputRow("Hold Place (s)", &m_buildHoldPlaceSeconds, 0.05f, 0.5f, "%.3f", 0.01f, 0.05f,
            u8"建築のボタン(壁・床・階段)をこの秒数より長く押すと、プレビューのまま置く。短く押した時はプレビューを持つだけ。"
            u8"Fortnite の「長押し時間」は 0.1 秒。")) {
            m_buildHoldPlaceSeconds = std::clamp(m_buildHoldPlaceSeconds, 0.05f, 0.5f);
        }
    }

    if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
        // 画面の出し方(2026-11-20 案Y。system/FramePacing)。デバイスを作る時に決まるので、起動し直すと効く。
        ImGui::Checkbox(reinterpret_cast<const char*>(u8"新しい画面の出し方(フリップ)"), &m_flipPresent);
        ImGui::SetItemTooltip("%s", reinterpret_cast<const char*>(
            u8"オン: 画面の塗り替えに合わせてフレームを始める(60FPS がそろう・カクつきが減る)。\n"
            u8"オフ: 11/20 までの出し方(65FPS の待ち)。\n"
            u8"Apply To Stage で保存し、起動し直すと効く。"));
        ImGui::TextDisabled("%s", reinterpret_cast<const char*>(FramePacing::IsFlipActive()
            ? u8"今: 新しい出し方で動いている"
            : (FramePacing::IsFlipRequested() ? u8"今: 今までの出し方(新しい出し方を作れなかった・自走検証)" : u8"今: 今までの出し方")));
        // ゲームのUIの大きさ(2026-11-24 依頼者)。HUD・ポーズ・設定・確かめる窓・クリア画面・ステージの文に掛ける。
        // 変えるとフォントを焼き直すので、スライダーを離した時に入れる。
        sliderAndInputRow(reinterpret_cast<const char*>(u8"UIの大きさ"), &m_uiScale, ImGuiSystem::kUiScaleMin, ImGuiSystem::kUiScaleMax,
            "%.2f", 0.05f, 0.25f,
            u8"ゲームの画面に出すUI(ハート・建築バー・照準・警告文・やることリスト・ポーズ・設定・クリア画面・ステージの文など)の大きさ。\n"
            u8"1 = 今まで。0.05 刻み。スライダーを離すと文字を焼き直して入る。Apply To Stage で保存(全ステージ共通)。");
        m_uiScale = std::clamp(m_uiScale, ImGuiSystem::kUiScaleMin, ImGuiSystem::kUiScaleMax);
        if (!ImGui::IsAnyItemActive()) {
            ImGuiSystem::SetUiScale(m_uiScale);
        }
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= sliderAndInputRow("Mouse Sensitivity", &m_tpsMouseSensitivity, 0.0001f, 0.02f, "%.4f", 0.0001f, 0.001f,
            u8"マウスを動かした時のカメラの回りやすさ。");
        changed |= sliderAndInputRow("Camera Distance", &m_tpsCameraDistance, 60.0f, 500.0f, "%.1f", 1.0f, 10.0f,
            u8"カメラをキャラからどれだけ離すか(最大距離)。"
            u8"建築や壁に当たると自動で縮む。建築の照準はカメラ位置から撃つので、この値で狙いも変わる。");
        changed |= sliderAndInputRow("Camera Height", &m_tpsCameraTargetHeight, 10.0f, 160.0f, "%.1f", 1.0f, 10.0f,
            u8"カメラが見る注視点の高さ(足元からの高さ)。");
        // ダッシュ中のカメラの揺れ(2026-11-17)。オン/オフはポーズの設定の「ゲーム」タブ。
        sliderAndInputRow("Dash Bob (deg)", &m_dashBobDegrees, 0.0f, 3.0f, "%.2f", 0.01f, 0.1f,
            u8"ダッシュ中、足が着くたびにカメラが上を向く角度(片側・度)。見た目だけで、建築の照準は揺れない。"
            u8"Fortnite の動画では 0.1〜0.25。0 で揺れない。");
        sliderAndInputRow("Dash Bob Blend (s)", &m_dashBobBlendSeconds, 0.01f, 1.0f, "%.2f", 0.01f, 0.05f,
            u8"ダッシュを始めた時・やめた時に、揺れが入る・抜けるまでの秒数。");
        m_dashBobDegrees = std::clamp(m_dashBobDegrees, 0.0f, 3.0f);
        m_dashBobBlendSeconds = std::clamp(m_dashBobBlendSeconds, 0.01f, 1.0f);
        // ダッシュ中に視野を広げる(2026-12-04 依頼者。Fortnite と同じ)。オン/オフはポーズの設定の「ゲーム」タブ。
        sliderAndInputRow("Dash FOV Scale", &m_dashFovScale, 1.0f, 1.5f, "%.3f", 0.01f, 0.05f,
            u8"ダッシュ中に視野をどれだけ広げるか(tan(視野の半分) に掛ける倍率)。1 で広げない。"
            u8"Fortnite の動画では 約 1.17(縦の視野 50° → 約 57°。画面の物が真ん中へ 約 15% 寄る)。");
        sliderAndInputRow("Dash FOV Seconds", &m_dashFovSeconds, 0.01f, 1.5f, "%.2f", 0.01f, 0.05f,
            u8"ダッシュを始めた時に広がりきるまで・やめた時に戻りきるまでの秒数。Fortnite は約 0.35 秒。");
        m_dashFovScale = std::clamp(m_dashFovScale, 1.0f, 1.5f);
        m_dashFovSeconds = std::clamp(m_dashFovSeconds, 0.01f, 1.5f);
        ImGui::TextDisabled("%s %.1f", reinterpret_cast<const char*>(u8"今の縦の視野(度):"), CameraFov::GetDegrees());

        // マウスを動かさずにCamera Yawだけを直接操作できるデバッグ用スライダー。
        // 値は保存しない(その場でCameraへ書き込むだけの、いじり用のライブ値)。
        // Yaw Follow(Movement欄)の遊び/追従の検証に、WASD入力と組み合わせて使う想定。
        if (m_tpsCamera) {
            float cameraYawDegrees = RadiansToDegrees(m_tpsCamera->GetYaw());
            if (sliderAndInputRow("Camera Yaw (Debug)", &cameraYawDegrees, -180.0f, 180.0f, "%.1f", 1.0f, 15.0f,
                u8"マウスを動かさずにカメラの向きだけを変える検証用(度)。この値は保存しない。")) {
                m_tpsCamera->SetYaw(DegreesToRadians(cameraYawDegrees));
            }
        }

        if (changed) {
            m_tpsCameraDistance = std::clamp(m_tpsCameraDistance, 60.0f, 500.0f);
            m_tpsCameraTargetHeight = std::clamp(m_tpsCameraTargetHeight, 10.0f, 160.0f);
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Jump", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= sliderAndInputRow("Jump Power", &m_playerJumpPower, 0.0f, 1200.0f, "%.1f", 1.0f, 10.0f,
            u8"ジャンプした瞬間の上向きの速さ。跳べる高さは Jump Power x Jump Power / (2 x Gravity)"
            u8"(420 と 980 で約 90 = 1 マス分)。");
        changed |= sliderAndInputRow("Gravity", &m_playerGravity, 0.0f, 2400.0f, "%.1f", 1.0f, 10.0f,
            u8"1 秒あたりに加わる下向きの速さ。大きいほど早く落ちる。");
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Collision", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        // 体の当たり判定は高さ 3 段(脚・胴・頭)。段ごとに太さと上端の高さを決める。
        constexpr const char8_t* kLegRadiusTip =
            u8"脚の段(足元 〜 Leg Top)の半径。壁の下の方にぶつかる太さ。"
            u8"設定ファイルに無い時は胴と同じ太さで始まる(今までと同じ動き)。";
        constexpr const char8_t* kLegTopTip =
            u8"脚の段の上端(足元からの高さ)。ここから上は胴の段。"
            u8"モデルでは股の高さが約 30。胴の上端より上にはできない。";
        constexpr const char8_t* kRadiusTip =
            u8"胴の段(Leg Top 〜 Torso Top)の半径。壁の中ほどにぶつかる太さ。既定は 18。";
        constexpr const char8_t* kHeightTip =
            u8"胴の段の上端 = 壁にぶつかる体の高さ(足元から)。既定は 40。"
            u8"モデルでは肩の高さが約 46。上げすぎると、編集で開けた扉の上の枠"
            u8"(下端 約 52)に当たって通れなくなる。";
        constexpr const char8_t* kHeadRadiusTip =
            u8"頭の段の半径。床の板・天井・階段の裏に頭をぶつける判定だけに使う"
            u8"(壁には使わない)。既定は 10。";
        constexpr const char8_t* kHeadTopTip =
            u8"頭のてっぺんの高さ(足元から) = 見た目の身長。既定は 55。"
            u8"床の板の下をくぐれるか・階段の下に潜れるかがこの高さで決まる。";
        constexpr const char8_t* kMarginTip =
            u8"足場判定の余裕。床や階段の縁から、これだけ外へはみ出しても立っていられる。"
            u8"小さくするほど縁で落ちやすくなる。既定は 8。"
            u8"編集で開けた 1 マスの穴(45)で落ちる範囲は「45 - この値 x 2」。"
            u8"Foot Support Circle Visible で足元に緑の円として見える。";
        constexpr const char8_t* kStepUpTip =
            u8"階段を歩いて登れる段差の上限。直近で接地していた面から見て、"
            u8"これより高い踏み面へは歩いて入れない(ジャンプなら、足元が踏み面より上の所に"
            u8"着地できる)。既定は 30。"
            u8"Ground / Step Line Visible のピンクの線がこの高さ。";

        // 調整用の値は「スライダー」と「直接入力」の2段で出す(9/17 依頼者指定)。
        const auto sliderAndInput = [&](const char* label, const char* id, float* value,
            float minValue, float maxValue, const char8_t* tip) {
            LabelWithTooltipJa(label, tip);
            const std::string sliderId = std::string("##") + id + "Slider";
            const std::string inputId = std::string("##") + id + "Input";
            changed |= ImGui::SliderFloat(sliderId.c_str(), value, minValue, maxValue, "%.1f");
            ItemTooltipJa(tip);
            changed |= ImGui::InputFloat(inputId.c_str(), value, 0.5f, 5.0f, "%.1f");
            ItemTooltipJa(tip);
        };
        ImGui::TextUnformatted("Legs (green)");
        ItemTooltipJa(u8"脚の段。足元から Leg Top まで。");
        sliderAndInput("Leg Radius", "LegRadius", &m_playerLegRadius, 1.0f, 60.0f, kLegRadiusTip);
        sliderAndInput("Leg Top", "LegTop", &m_playerLegHeight, 1.0f, 120.0f, kLegTopTip);
        ImGui::TextUnformatted("Torso (yellow)");
        ItemTooltipJa(u8"胴の段。Leg Top から Torso Top まで。");
        sliderAndInput("Torso Radius", "TorsoRadius", &m_playerCollisionRadius, 1.0f, 60.0f, kRadiusTip);
        sliderAndInput("Torso Top", "TorsoTop", &m_playerCollisionHeight, 1.0f, 120.0f, kHeightTip);
        ImGui::TextUnformatted("Head (cyan)");
        ItemTooltipJa(u8"頭の段。床の板・天井・階段の裏に頭をぶつける判定だけに使う。");
        sliderAndInput("Head Radius", "HeadRadius", &m_playerHeadRadius, 1.0f, 30.0f, kHeadRadiusTip);
        sliderAndInput("Head Top", "HeadTop", &m_playerHeadTopHeight, 1.0f, 120.0f, kHeadTopTip);
        if (ImGui::Button("Fit To Model")) {
            // Y Bot の待機の姿勢から測った値(Blender で段ごとの頂点の広がりを測定)。
            // 脚: 股の高さ 30・つま先を含む太さ 約 10 / 胴: 肩の高さ 46・腕を含む太さ 約 9 /
            // 頭: 頭のてっぺん 55・頭の太さ 約 5。
            m_playerLegRadius = 10.0f;
            m_playerLegHeight = 30.0f;
            m_playerCollisionRadius = 9.0f;
            m_playerCollisionHeight = 46.0f;
            m_playerHeadRadius = 5.0f;
            m_playerHeadTopHeight = 55.0f;
            changed = true;
        }
        ItemTooltipJa(
            u8"モデル(Y Bot の待機の姿勢)から測った値を 6 つまとめて入れる。"
            u8"脚 半径 10・上端 30 / 胴 半径 9・上端 46 / 頭 半径 5・上端 55。"
            u8"Save で保存するまでは設定ファイルは変わらない。");
        ImGui::SameLine();
        if (ImGui::Button("Reset To Default")) {
            m_playerLegRadius = 18.0f;
            m_playerLegHeight = 24.0f;
            m_playerCollisionRadius = 18.0f;
            m_playerCollisionHeight = 40.0f;
            m_playerHeadRadius = BuildingManager::kPlayerHeadRadius;
            m_playerHeadTopHeight = BuildingManager::kPlayerHeadTopHeight;
            changed = true;
        }
        ItemTooltipJa(
            u8"コードの既定値に戻す(脚・胴 とも半径 18・胴の上端 40 / 頭 半径 10・上端 55)。");

        ImGui::Separator();
        LabelWithTooltipJa("Foot Support Margin", kMarginTip);
        changed |= ImGui::SliderFloat("##FootSupportMarginSlider", &m_playerFootSupportMargin, 0.0f, 45.0f, "%.1f");
        ItemTooltipJa(kMarginTip);
        changed |= ImGui::InputFloat("##FootSupportMarginInput", &m_playerFootSupportMargin, 1.0f, 5.0f, "%.1f");
        ItemTooltipJa(kMarginTip);
        LabelWithTooltipJa("Stairs Step Up Height", kStepUpTip);
        changed |= ImGui::SliderFloat("##StairsStepUpSlider", &m_playerStairsStepUpHeight, 0.0f, 90.0f, "%.1f");
        ItemTooltipJa(kStepUpTip);
        changed |= ImGui::InputFloat("##StairsStepUpInput", &m_playerStairsStepUpHeight, 1.0f, 5.0f, "%.1f");
        ItemTooltipJa(kStepUpTip);

        ImGui::Separator();
        changed |= ImGui::Checkbox("Collision Visible", &m_showPlayerCollision);
        ItemTooltipJa(u8"体の当たり判定を表示する。黄緑 = 脚の段、黄色 = 胴の段(どちらも半透明の円柱)。");
        changed |= ImGui::Checkbox("Foot Support Circle Visible", &m_showPlayerSupportCircle);
        ItemTooltipJa(
            u8"足場判定の円を、足元に緑の円盤で表示する。半径は上の Foot Support Margin。"
            u8"床や階段の縁からどれだけはみ出して立てるかが目で見える。");
        changed |= ImGui::Checkbox("Head Circle Visible", &m_showPlayerHeadCircle);
        ItemTooltipJa(
            u8"頭の段を水色の球で表示する(半径 Head Radius・てっぺんが Head Top)。"
            u8"床の板・天井に頭をぶつける判定だけに使い、壁には使わない。");
        changed |= ImGui::Checkbox("Visual Height Line Visible", &m_showPlayerVisualHeightLine);
        ItemTooltipJa(
            u8"高さの基準線を 2 本出す。オレンジ = 頭のてっぺん(Head Top)、"
            u8"うすいオレンジ = 壁にぶつかる体の上端(Torso Top)。"
            u8"この 2 本の差が「見た目では当たっているのに通り抜ける」原因。");
        changed |= ImGui::Checkbox("Ground / Step Line Visible", &m_showPlayerStepLine);
        ItemTooltipJa(
            u8"高さの基準線を 2 本出す。紫 = 直近で接地していた面、"
            u8"ピンク = 歩いて登れる段差の上限(接地面 + Stairs Step Up Height)。"
            u8"ピンクの線が階段の斜面と交わる所が「ここまでは歩いて乗れる」の境目。"
            u8"線は隣のマスまで届く 1 マス分の大きさで描く。");
        // 建築ごとの当たり判定のワイヤーは、エディタの Hierarchy の「建築」の欄へ移した(2026-11-18 依頼者「建築関連はここにまとめる」)。
        if (changed) {
            ApplyPlayerDebugParameters();
        }
        ImGui::Text("Building Collision: %s",
            (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
        ItemTooltipJa(u8"このフレームで建築に当たって押し戻されたかどうか。");

        // 比較用: すでに詰め終わっていて、コードに直書きしている値をここに全部出す
        // (9/17 依頼者指定「調整済みの数値は Inspector で絶対に見えるようにする」)。
        ImGui::Separator();
        ImGui::TextUnformatted("Tuned values (read only)");
        ItemTooltipJa(
            u8"すでに詰め終わっている数値の一覧。上の調整値と見比べる用で、ここからは変更できない。");
        ImGui::Text("Legs  radius / top   : %.1f / %.1f", m_playerLegRadius, m_playerLegHeight);
        ItemTooltipJa(u8"脚の段の 半径 / 上端の高さ。");
        ImGui::Text("Torso radius / top   : %.1f / %.1f", m_playerCollisionRadius, m_playerCollisionHeight);
        ItemTooltipJa(u8"胴の段の 半径 / 上端の高さ(= 壁にぶつかる体の高さ)。");
        ImGui::Text("Head  radius / top   : %.1f / %.1f (default %.1f / %.1f)",
            m_playerHeadRadius, m_playerHeadTopHeight,
            BuildingManager::kPlayerHeadRadius, BuildingManager::kPlayerHeadTopHeight);
        ItemTooltipJa(u8"頭の段の 半径 / てっぺんの高さ(= 見た目の身長)と、その既定値。");
        ImGui::Text("Foot support margin  : %.1f (default %.1f)", m_playerFootSupportMargin, 8.0f);
        ItemTooltipJa(u8"いま効いている足場判定の余裕と、その既定値。");
        ImGui::Text("Stairs step up       : %.1f (default %.1f)",
            m_playerStairsStepUpHeight, BuildingManager::kStairsStepUpHeight);
        ItemTooltipJa(u8"いま効いている「階段を歩いて登れる段差の上限」と、その既定値。");
        ImGui::Text("Grid size            : %.1f", m_buildGridSpacing);
        ItemTooltipJa(u8"建築 1 マスの大きさ。1 マス = 壁 1 枚 = 編集 3x3 セル。");
        ImGui::Text("Edit cell (grid / 3) : %.1f", m_buildGridSpacing / 3.0f);
        ItemTooltipJa(u8"編集で抜ける 1 セルの大きさ(グリッドの 1/3)。床の穴の大きさの基準。");
        ImGui::Text("Wall thickness       : %.1f", m_wallThickness);
        ItemTooltipJa(u8"壁の厚み。");
        ImGui::Text("Floor thickness      : %.1f", m_floorThickness);
        ItemTooltipJa(u8"床の板の厚み。頭がぶつかる板の下面の高さに効く。");
        ImGui::Text("Stairs thickness     : %.1f", m_stairsThickness);
        ItemTooltipJa(u8"階段の板の厚み。");
        ImGui::Text("Jump power / gravity : %.1f / %.1f", m_playerJumpPower, m_playerGravity);
        ItemTooltipJa(u8"ジャンプの初速と重力。跳べる高さはこの 2 つで決まる。");
        ImGui::Text("Move / sprint speed  : %.1f / %.1f", m_playerMoveSpeed, m_playerSprintSpeed);
        ItemTooltipJa(u8"歩く速さと、ダッシュ(Shift)の速さ。");
        if (m_playerGroundCollisionComponent) {
            ImGui::Text("Last grounded Y      : %.1f", m_playerGroundCollisionComponent->GetLastGroundedY());
            ItemTooltipJa(
                u8"直近で接地していた面の高さ。階段の段差判定(Stairs Step Up Height)の基準になる値で、"
                u8"歩いて登っている間は毎フレーム更新される。");
        }
    }

    if (ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button("Reset Position")) {
            ResetPlayerPosition();
        }
        ItemTooltipJa(u8"キャラをステージのスタート地点へ戻す。");
        ImGui::InputFloat3("Teleport", &m_playerTeleportPosition.x);
        ItemTooltipJa(u8"飛ばしたい座標(X / Y / Z)。入力しただけでは動かず、右のボタンで実行する。");
        ImGui::SameLine();
        if (ImGui::Button("Apply Teleport")) {
            TeleportPlayerToDebugPosition();
        }
        ItemTooltipJa(u8"左に入力した座標へキャラを瞬間移動させる。");
    }

    ImGui::Separator();
    // エディタではステージと同じく Apply To Stage でまとめて保存する(2026-11-04 依頼者指定)。
    if (m_isStageEditorEditor) {
        if (HasUnsavedDebugSettings()) {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s", U8(u8"未保存の設定値があります"));
        }
        ImGui::TextDisabled("%s", U8(u8"保存は上の Apply To Stage(ステージの配置とまとめて保存)"));
        return;
    }
    // このウィンドウで調整した値は自動保存しない。誤操作で戻せなくなるのを防ぐため、
    // 明示的にボタンを押した時だけファイル(GameSceneDebugSettings.txt)へ反映する。
    if (ImGui::Button("Save Player Settings")) {
        SaveDebugSettings();
    }
    ItemTooltipJa(
        u8"このウィンドウで調整した値を GameSceneDebugSettings.txt へ保存する。"
        u8"押すまでは保存されないので、いじって気に入らなければ押さずに戻せる。");
    ImGui::SameLine();
    if (ImGui::Button("Load Player Settings")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
            CaptureSavedDebugSettings();
        }
    }
    ItemTooltipJa(u8"保存してある値を読み込んで、今の調整を上書きする。");
    if (HasUnsavedDebugSettings()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), "%s", U8(u8"未保存"));
    }
}

#if GAME_ENABLE_DEBUG_UI

// -----------------------------
//  建築システム用DebugUIを描画する。
// -----------------------------
void GameScene::DrawBuildingDebugWindow()
{
    ImGui::Begin("\xE5\xBB\xBA\xE7\xAF\x89");

    if (ImGui::Checkbox("\xE5\xBB\xBA\xE7\xAF\x89\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89 (B)", &m_isBuildingMode)) {
        ResetToEditableWallIfLeavingCreateStageMode();
        RefreshWallPreview();
    }

    ImGui::Text("\xE9\x85\x8D\xE7\xBD\xAE:");
    int pieceModeValue = static_cast<int>(m_buildPieceMode);
    bool pieceModeChanged = false;
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE7\xB7\xA8\xE9\x9B\x86\xE5\xA3\x81", &pieceModeValue, static_cast<int>(BuildPieceMode::EditableWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE7\xB7\xA8\xE9\x9B\x86\xE5\xBA\x8A", &pieceModeValue, static_cast<int>(BuildPieceMode::EditableFloor));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\xA3\x81", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\xBA\x8A", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainFloor));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE9\x9A\x8E\xE6\xAE\xB5", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainStairs));
    if (pieceModeChanged) {
        m_buildPieceMode = static_cast<BuildPieceMode>(pieceModeValue);
        RefreshWallPreview();
    }

    ImGui::Checkbox("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE8\xA1\xA8\xE7\xA4\xBA", &m_isBuildGridVisible);

    // 編集の形の決まりと形のお手本(EditPatterns.txt)。
    if (ImGui::Button(reinterpret_cast<const char*>(u8"EditPatterns.txt を読み直す"))) {
        LoadEditPatterns();
    }
    ImGui::SameLine();
    ImGui::Text(reinterpret_cast<const char*>(u8"使える形: 壁 %d / 床 %d"),
        EditPatterns::Get().CountAllowed(EditPatterns::Kind::Wall), EditPatterns::Get().CountAllowed(EditPatterns::Kind::Floor));
    for (const std::string& line : m_editPatternsLog) {
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "%s", line.c_str());
    }

    bool settingsChanged = false;
    bool settingsCommitted = false;
    int gridSizeValue = static_cast<int>(m_buildGridSpacing);
    ImGui::PushItemWidth(220.0f);
    ImGui::Text("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE3\x82\xB5\xE3\x82\xA4\xE3\x82\xBA");
    ImGui::SameLine(160.0f);
    if (ImGui::SliderInt("##BuildGridSize", &gridSizeValue, static_cast<int>(kMinimumGridSize), static_cast<int>(kMaximumGridSize))) {
        m_buildGridSpacing = static_cast<float>(gridSizeValue);
        settingsChanged = true;
    }
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xA3\x81\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##WallThickness", &m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xBA\x8A\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##FloorThickness", &m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##StairsThickness", &m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xBB\xBA\xE7\xAF\x89\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##BuildDistance", &m_buildDistance, 40.0f, 900.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE6\x9C\x80\xE5\xA4\xA7\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##BuildMaxDistance", &m_buildMaxDistance, 80.0f, 1200.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##EditDistance", &m_editDistance, 1.0f, 900.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::PopItemWidth();

    if (settingsChanged) {
        ApplyDebugSettings();
    }
    if (settingsCommitted) {
        SaveDebugSettings();
    }

    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC\xE5\xBB\xBA\xE7\xAF\x89: %d / %d",
        static_cast<int>(m_buildingManager.GetPlayerPlacedCount()),
        static_cast<int>(GetPlayerPieceLimit()));
    ImGui::Text("\xE7\xB7\x8F\xE5\xBB\xBA\xE7\xAF\x89\xE6\x95\xB0: %d", static_cast<int>(m_buildingManager.GetPlacedCount()));
    ImGui::Text("\xE9\x85\x8D\xE7\xBD\xAE\xE5\x8F\xAF\xE8\x83\xBD: %s", m_isWallPreviewPlaceable ? "OK" : "NG");
    ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89: %s", m_isWallEditMode ? "\xE3\x82\xAA\xE3\x83\xB3" : "\xE3\x82\xAA\xE3\x83\x95");
    ImGui::Text("\xE3\x82\xAB\xE3\x83\xBC\xE3\x82\xBD\xE3\x83\xAB\xE9\xAB\x98\xE3\x81\x95\xE8\xA3\x9C\xE6\xAD\xA3: %d", CalculateCursorVerticalLayerOffset());
    ImGui::Text("\xE3\x82\xAB\xE3\x83\xBC\xE3\x82\xBD\xE3\x83\xAB\xE9\x85\x8D\xE7\xBD\xAE\xE5\x88\xA4\xE5\xAE\x9A\x28\x55\x49\xE8\x89\xB2\x29: %s", IsCurrentCursorPlacementValid() ? "\xE7\x99\xBD\x28\x4F\x4B\x29" : "\xE8\xB5\xA4\x28\x4E\x47\x29");
    const auto& placedPieces = m_buildingManager.GetPieces();
    if (!placedPieces.empty()) {
        const auto& cells = placedPieces.back().placement.wallCells;
        ImGui::Text("\xE6\x9C\x80\xE5\xBE\x8C\xE3\x81\xAE\xE5\xA3\x81\xE3\x81\xAE\xE5\x88\xA4\xE5\xAE\x9A\xE3\x82\xBB\xE3\x83\xAB");
        ImGui::Text("\xE4\xB8\x8A\xE6\xAE\xB5: %s/%s/%s", cells[0] ? "ON" : "OFF", cells[1] ? "ON" : "OFF", cells[2] ? "ON" : "OFF");
        ImGui::Text("\xE4\xB8\xAD\xE6\xAE\xB5: %s/%s/%s", cells[3] ? "ON" : "OFF", cells[4] ? "ON" : "OFF", cells[5] ? "ON" : "OFF");
        ImGui::Text("\xE4\xB8\x8B\xE6\xAE\xB5: %s/%s/%s", cells[6] ? "ON" : "OFF", cells[7] ? "ON" : "OFF", cells[8] ? "ON" : "OFF");
    }
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC\xE5\xBA\xA7\xE6\xA8\x99: %.1f, %.1f, %.1f",
        m_wallPreviewPlacement.position.x,
        m_wallPreviewPlacement.position.y,
        m_wallPreviewPlacement.position.z);
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89: %d, %d, %d",
        m_wallPreviewPlacement.gridCoord.x,
        m_wallPreviewPlacement.gridCoord.y,
        m_wallPreviewPlacement.gridCoord.z);
    ImGui::Text("\xE5\x90\x91\xE3\x81\x8D: %d", m_wallYawQuarterTurns);

    if (ImGui::Button("\xE9\x85\x8D\xE7\xBD\xAE")) {
        TryPlacePreviewWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\x85\x83\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x99")) {
        DeleteLastWall();
    }

    if (ImGui::Button("\xE5\x85\xA8\xE5\xBB\xBA\xE7\xAF\x89\xE3\x82\x92\xE5\x89\x8A\xE9\x99\xA4")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\x86\x8D\xE8\xAA\xAD\xE8\xBE\xBC")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
    }

    if (!m_lastEditMessage.empty()) {
        ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE3\x83\xA1\xE3\x83\x83\xE3\x82\xBB\xE3\x83\xBC\xE3\x82\xB8: %s", m_lastEditMessage.c_str());
    }
    ImGui::Text("\xE6\x93\x8D\xE4\xBD\x9C: B / \xE5\xB7\xA6\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\xAF\x45\x6E\x74\x65\x72\xE3\x81\xA7\xE9\x85\x8D\xE7\xBD\xAE / F / Backspace");
    ImGui::Text("\xE6\x93\x8D\xE4\xBD\x9C: C / 1:\xE5\xA3\x81 / 2:\xE5\xBA\x8A / 3:\xE9\x9A\x8E\xE6\xAE\xB5");

    ImGui::Separator();
    ImGui::Text("\x41\x49\xE3\x83\x87\xE3\x83\x90\xE3\x83\x83\xE3\x82\xB0\xE3\x82\xB9\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x97\xE3\x83\x88: %s", m_debugScriptActive ? "\xE5\xAE\x9F\xE8\xA1\x8C\xE4\xB8\xAD" : "\xE5\xBE\x85\xE6\xA9\x9F\xE4\xB8\xAD");
    ImGui::Text("\xE3\x82\xB9\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x97\xE3\x83\x88\xE8\xA1\x8C: %d / %d",
        static_cast<int>(m_debugScriptIndex),
        static_cast<int>(m_debugScriptLines.size()));
    if (!m_debugScriptStatus.empty()) {
        ImGui::Text("\xE7\x8A\xB6\xE6\x85\x8B: %s", m_debugScriptStatus.c_str());
    }
    if (ImGui::Button("\x44\x65\x62\x75\x67\x53\x63\x72\x69\x70\x74\x2E\x74\x78\x74\xE3\x82\x92\xE5\x86\x8D\xE8\xAA\xAD\xE8\xBE\xBC")) {
        LoadDebugScriptIfPresent();
    }

    ImGui::End();
}

// -----------------------------
//  ステージ作成(Plain Wall/Floor/Stairs)専用DebugUIを描画する。
//  建築ウィンドウから独立させ、Cキー+1/2/3キーでのステージ組み立てに
//  必要な操作をこのウィンドウ1つにまとめる。
// -----------------------------
void GameScene::DrawCreateStageDebugWindow()
{
    ImGui::Begin("CreateStage");

    bool createStageModeValue = m_isCreateStageMode;
    if (ImGui::Checkbox(
        "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE4\xBD\x9C\xE6\x88\x90\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89" " (C)",
        &createStageModeValue)) {
        SetCreateStageMode(createStageModeValue);
    }

    ImGui::Text(
        "\xE9\x85\x8D\xE7\xBD\xAE\xE3\x82\xAD\xE3\x83\xBC" ": 1=" "\xE5\xA3\x81" " / 2=" "\xE5\xBA\x8A" " / 3=" "\xE9\x9A\x8E\xE6\xAE\xB5");

    ImGui::BeginDisabled(!m_isCreateStageMode);
    if (ImGui::Button("\xE5\xA3\x81\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (1)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainWall);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\xBA\x8A\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (2)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainFloor);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (3)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainStairs);
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    // 制限時間の調整。+/-ボタンで1秒単位、ReStartボタンで即座に反映して
    // Playing状態を最初から(タイマー含め)やり直す。OFF の間はタイマーを表示も計算もしない(ライフ制のみ)。
    ImGui::Checkbox("Use Timer##TimerEnabled", &m_stageTimerEnabled);
    ImGui::Text("Time Limit: %.0f s", m_stageTimeLimitSeconds);
    if (ImGui::Button("-##TimeLimit")) {
        m_stageTimeLimitSeconds = std::max(1.0f, m_stageTimeLimitSeconds - 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##TimeLimit")) {
        m_stageTimeLimitSeconds = std::min(300.0f, m_stageTimeLimitSeconds + 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("ReStart")) {
        RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save##TimeLimit")) {
        // GameSceneDebugSettings.txtのTimeLimitキーへ保存し、再起動後も
        // -/+で調整した秒数を引き継げるようにする。
        SaveDebugSettings();
    }

    // ライフの数(既定3)。ReStart で反映し、Save で GameSceneDebugSettings.txt の LifeStock キーへ保存する。
    ImGui::Text("Life Stock: %d  (Now: %d)", m_lifeStock, m_livesRemaining);
    if (ImGui::Button("-##LifeStock")) {
        m_lifeStock = std::max(1, m_lifeStock - 1);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##LifeStock")) {
        m_lifeStock = std::min(kMaxLifeStock, m_lifeStock + 1);
    }
    ImGui::SameLine();
    if (ImGui::Button("ReStart##LifeStock")) {
        RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save##LifeStock")) {
        SaveDebugSettings();
    }

    ImGui::Separator();

    // 資料の Before/After 撮影用。行動誘導の矢印を一時的に消す(保存はしない)。
    ImGui::Checkbox("Hide Guide Arrow (Screenshot)##GuideArrow", &m_debugHideGuideArrow);
    // 資料の Before/After 撮影用。OFF でやられた時の死因表示と待ち時間を無くす(従来の見た目。保存はしない)。
    ImGui::Checkbox("Death Feedback (Before/After)##DeathFeedback", &m_deathFeedbackEnabled);
    // やられた時の ② の形を見比べる(D2。保存はしない。決まったら初めの値にする)。
    ImGui::Combo("Death Hop Style##DeathHopStyle", &m_deathHopStyle, "0: Hop & fall\0" "1: Blink in place\0" "2: Short hop\0");
    // ステージ進捗バーの表示切り替え(資料の撮影用。保存はしない)。
    ImGui::Checkbox("Stage Progress Bar##ProgressBar", &m_stageProgressBarEnabled);

    // とげゾーンに来た時のカメラ演出。Test で今の位置から再生、Save で GameSceneDebugSettings.txt へ保存する。
    // Enabled は新チュートリアルのカメラ演出(CAMCUE)の ON/OFF も兼ねる。
    if (ImGui::TreeNode("Camera Cue (Spike Zone)##CameraCue")) {
        ImGui::Checkbox("Enabled##CameraCue", &m_cameraCueEnabled);
        ImGui::SameLine();
        ImGui::Checkbox("Lock Input##CameraCue", &m_cameraCueLockInput);
        ImGui::DragFloat3("Trigger Min##CameraCue", &m_cameraCueTriggerMin.x, 5.0f);
        ImGui::DragFloat3("Trigger Max##CameraCue", &m_cameraCueTriggerMax.x, 5.0f);
        ImGui::DragFloat3("Look Target##CameraCue", &m_cameraCueLookTarget.x, 5.0f);
        ImGui::SliderFloat("Turn (s)##CameraCue", &m_cameraCueTurnSeconds, 0.05f, 3.0f);
        ImGui::SliderFloat("Hold (s)##CameraCue", &m_cameraCueHoldSeconds, 0.0f, 5.0f);
        ImGui::SliderFloat("Return (s)##CameraCue", &m_cameraCueReturnSeconds, 0.05f, 3.0f);
        ImGui::Text("Played: %s / Active: %s", m_cameraCuePlayed ? "yes" : "no", m_cameraCueActive ? "yes" : "no");
        if (ImGui::Button("Test##CameraCue")) {
            StartTutorialCameraCue();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Played##CameraCue")) {
            m_cameraCuePlayed = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("Save##CameraCue")) {
            SaveDebugSettings();
        }
        ImGui::TreePop();
    }

    ImGui::Separator();

    // 厚み調整: 建築ウィンドウと同じ値をここからも触れるようにする。
    bool thicknessChanged = false;
    bool thicknessCommitted = false;

    thicknessChanged |= ImGui::SliderFloat("\xE5\xA3\x81\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    thicknessChanged |= ImGui::SliderFloat("\xE5\xBA\x8A\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    thicknessChanged |= ImGui::SliderFloat("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    if (thicknessChanged) {
        NormalizeBuildingGridSettings();
    }
    if (thicknessCommitted) {
        // スライダー操作が終わった時点(ドラッグ終了/Enter確定)でファイルへ保存し、
        // 建築ウィンドウの他の値まで含めて再起動後も同じ厚みで再開できるようにする。
        SaveDebugSettings();
    }

    ImGui::Text("Player Pieces: %d / %d",
        static_cast<int>(m_buildingManager.GetPlayerPlacedCount()),
        static_cast<int>(GetPlayerPieceLimit()));
    ImGui::Text("Total Pieces: %d", static_cast<int>(m_buildingManager.GetPlacedCount()));

    const char* currentModeName = "PlainWall";
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
        currentModeName = "EditableWall";
        break;
    case BuildPieceMode::EditableFloor:
        currentModeName = "EditableFloor";
        break;
    case BuildPieceMode::PlainFloor:
        currentModeName = "PlainFloor";
        break;
    case BuildPieceMode::PlainStairs:
        currentModeName = "PlainStairs";
        break;
    case BuildPieceMode::PlainWall:
    default:
        currentModeName = "PlainWall";
        break;
    }
    ImGui::Text("Selected: %s", currentModeName);

    ImGui::Separator();

    if (ImGui::Button("\xE7\x9B\xB4\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE3\x82\x92\xE5\x89\x8A\xE9\x99\xA4")) {
        DeleteLastWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\x85\xA8\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE5\x89\x8A\xE9\x99\xA4")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE8\xAA\xAD\xE8\xBE\xBC")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
    }

    ImGui::End();
}

void GameScene::DrawWallEditDebugWindow()
{
    if (!m_isWallEditMode) {
        return;
    }

    ImGui::Begin("Building Edit Debug");
    ImGui::Text("Edit Mode: ON");
    const char* targetTypeName = "None";
    if (m_editTargetWallComponent) {
        const BuildingType targetType = m_editTargetWallComponent->GetPlacement().type;
        targetTypeName = (targetType == BuildingType::Floor) ? "Floor" : "Wall";
    }
    ImGui::Text("Target Type: %s", targetTypeName);
    ImGui::Text("Edit Distance: %.1f", m_editDistance);
    ImGui::Text("Mouse: %.1f, %.1f", m_debugEditMouseX, m_debugEditMouseY);
    ImGui::Text("Hit: %s / Inside: %s", m_debugEditPlaneHit ? "ON" : "OFF", m_debugEditInsideWall ? "ON" : "OFF");
    ImGui::Text("Local: %.1f, %.1f", m_debugEditLocalX, m_debugEditLocalY);
    ImGui::Text("Hovered Cell: %d", m_hoveredEditCell >= 0 ? m_hoveredEditCell + 1 : 0);
    const std::string selectedCellsText = BuildSelectedCellsText();
    ImGui::Text("Selected Cells: %s", selectedCellsText.c_str());
    if (m_editTargetWallComponent) {
        if (m_editTargetWallComponent->GetPlacement().type == BuildingType::Floor) {
            const std::array<bool, 4>& floorCells = m_editTargetWallComponent->GetFloorCells();
            std::string floorCellsText;
            for (bool cell : floorCells) {
                floorCellsText += cell ? '1' : '0';
            }
            ImGui::Text("Floor Cells: %s", floorCellsText.c_str());
        }
        else {
            const std::array<bool, 9>& wallCells = m_editTargetWallComponent->GetWallCells();
            std::string wallCellsText;
            for (bool cell : wallCells) {
                wallCellsText += cell ? '1' : '0';
            }
            ImGui::Text("Wall Cells: %s", wallCellsText.c_str());
        }
        ImGui::Text("IsSelecting: %s", m_isSelectingEditCells ? "true" : "false");
    }
    if (!m_lastEditMessage.empty()) {
        ImGui::Text("%s", m_lastEditMessage.c_str());
    }
    if (ImGui::Button("Cancel Edit (F)")) {
        CancelWallEdit();
    }
    ImGui::End();
}

// -----------------------------
//  Sound(BGM/SE)の動作確認用DebugUI。Debug/Develop限定(Releaseでは
//  GAME_ENABLE_DEBUG_UIごとコンパイル対象から外れる)。
// -----------------------------
void GameScene::DrawSoundDebugWindow()
{
    ImGui::Begin("Sound Debug");

    ImGui::Text("Initialized: %s", SoundManager::IsInitialized() ? "OK" : "NG");
    ImGui::Text("Current BGM: %s", SoundManager::HasCurrentBgm()
        ? SoundManager::GetBgmDisplayName(SoundManager::GetCurrentBgmId())
        : "None");
    ImGui::Text("BGM State: %s", !SoundManager::HasCurrentBgm() ? "Stopped"
        : (SoundManager::IsBgmPaused() ? "Paused" : "Playing"));

    float masterVolume = SoundManager::GetMasterVolume();
    if (ImGui::SliderFloat("Master Volume", &masterVolume, 0.0f, 1.0f)) {
        SoundManager::SetMasterVolume(masterVolume);
    }

    float bgmVolume = SoundManager::GetBGMVolume();
    if (ImGui::SliderFloat("BGM Volume", &bgmVolume, 0.0f, 1.0f)) {
        SoundManager::SetBGMVolume(bgmVolume);
    }

    float seVolume = SoundManager::GetSEVolume();
    if (ImGui::SliderFloat("SE Volume", &seVolume, 0.0f, 1.0f)) {
        SoundManager::SetSEVolume(seVolume);
    }

    if (ImGui::Button("Play BGM")) {
        SoundManager::PlayBGM(BgmId::Game, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop BGM")) {
        SoundManager::StopBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Pause BGM")) {
        SoundManager::PauseBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Resume BGM")) {
        SoundManager::ResumeBGM();
    }

    if (ImGui::Button("Play SE")) {
        SoundManager::PlaySE(SeId::UiSelect);
    }

    ImGui::End();
}

#pragma endregion
#endif
