// -----------------------------
//  落下地点の丸い影(課題「落ち影」用の一時的な物。2026-12-01 依頼者)。
//  キャラが空中にいる間、真下の床・階段(無ければ地面のあるステージの地面)に半透明の丸い影を出し、
//  どこに着地するかを分かりやすくする。高く跳ぶほど影は小さく薄くなる。
//  ★ 課題を出したら消す: このファイル・GameScene.h の「落下地点の丸い影」の宣言・呼び出し2か所
//    (GameSceneDraw.cpp の OnDrawAfterGameObjects / StageEditorController.cpp の RenderWorldInto)・
//    GameSceneDebugScript.cpp の呼び出し1行・vcxproj の登録・台本 DropShadowScript.txt。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/CylinderDrawer.h"

using namespace GameSceneInternal;

namespace
{
constexpr float kDropShadowRadiusScale = 1.6f;    // 影の半径 = 体の半径 × これ(足の下に収まる大きさ)
constexpr float kDropShadowMinScale = 0.6f;      // 一番高い時の大きさの割合
constexpr float kDropShadowFadeLevels = 3.0f;     // 何段の高さで一番小さく・薄くなるか
constexpr float kDropShadowAlphaNear = 0.55f;     // 床に近い時の濃さ
constexpr float kDropShadowAlphaFar = 0.3f;      // 一番高い時の濃さ
constexpr float kDropShadowLift = 0.8f;           // 床の上面から浮かせる高さ(ちらつかないように)
constexpr float kDropShadowThickness = 0.4f;
constexpr float kDropShadowMinHeight = 2.0f;      // 足元がこれより床に近い時は出さない(立っている時の影はシャドウマップに任せる)
}

// -----------------------------
//  今の丸い影の位置・半径・濃さ。出さない時は false。
// -----------------------------
bool GameScene::ComputeDropShadow(Vector3& outCenter, float& outRadius, float& outAlpha) const
{
    if (!m_dropShadowEnabled || !m_playerObject || !m_playerGroundCollisionComponent) {
        return false;
    }
    if (m_playerGroundCollisionComponent->IsGrounded()) {
        return false;
    }
    const Vector3 feet = m_playerObject->GetTransform().GetPosition();

    // 真下の床・階段の上面。無ければ、地面を描いているステージ(フリービルドなど)の地面。
    // 雲の上のステージで下に何も無い時は出さない(落ちたらやられる所だと分かる)。
    float topY = 0.0f;
    if (!TryGetFloorTopBelow(feet, topY)) {
        if (!m_groundRenderComponent || !m_groundRenderComponent->IsVisible() || feet.y < kBuildingGroundY) {
            return false;
        }
        topY = kBuildingGroundY;
    }
    const float height = feet.y - topY;
    if (height < kDropShadowMinHeight) {
        return false;
    }

    const float level = std::max(1.0f, m_buildLevelHeight);
    const float t = std::clamp(height / (level * kDropShadowFadeLevels), 0.0f, 1.0f);
    outCenter = Vector3(feet.x, topY + kDropShadowLift, feet.z);
    outRadius = GetPlayerBodyRadius() * kDropShadowRadiusScale * (1.0f - (1.0f - kDropShadowMinScale) * t);
    outAlpha = kDropShadowAlphaNear + (kDropShadowAlphaFar - kDropShadowAlphaNear) * t;
    return true;
}

// -----------------------------
//  全部描いた後に、奥行きを書かずに重ねる(足元の矢印と同じ)。
// -----------------------------
void GameScene::DrawDropShadow() const
{
    if (ShadowMap::IsInPass()) {
        return;
    }
    Vector3 center;
    float radius = 0.0f;
    float alpha = 0.0f;
    if (!ComputeDropShadow(center, radius, alpha)) {
        return;
    }
    Renderer::SetDepthReadOnly();
    CylinderDrawerDraw(Matrix4x4::CreateScale(radius, kDropShadowThickness, radius)
        * Matrix4x4::CreateTranslation(center.x, center.y, center.z),
        Color(0.05f, 0.05f, 0.08f, alpha));
    Renderer::SetDepthEnable(true);
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本: DROP_SHADOW 0|1 … 出すか / ASSERT_DROP_SHADOW 0|1 [床の上面の y] … 今出しているか(y はグリッド 90 の数)
// -----------------------------
bool GameScene::ExecuteDebugScriptDropShadowCommand(const std::string& command, std::istringstream& args)
{
    if (command == "DROP_SHADOW") {
        int on = 1;
        args >> on;
        m_dropShadowEnabled = (on != 0);
        m_debugScriptStatus = "DROP_SHADOW: OK";
        return true;
    }
    if (command == "ASSERT_DROP_SHADOW") {
        int want = 1;
        args >> want;
        Vector3 center;
        float radius = 0.0f;
        float alpha = 0.0f;
        const bool shown = ComputeDropShadow(center, radius, alpha);
        std::string error;
        if (shown != (want != 0)) {
            error = std::string("shown ") + (shown ? "1" : "0");
        }
        float wantY = 0.0f;
        if (error.empty() && shown && (args >> wantY)) {
            const float topY = center.y - kDropShadowLift;
            if (std::abs(topY - wantY * m_stageScale.v) > 1.0f) {
                error = "y " + std::to_string(topY);
            }
        }
        if (!error.empty()) {
            m_debugScriptStatus = "ASSERT_DROP_SHADOW: " + error;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_DROP_SHADOW: OK r=" + std::to_string(radius) + " a=" + std::to_string(alpha);
        }
        return true;
    }
    return false;
}
#endif
