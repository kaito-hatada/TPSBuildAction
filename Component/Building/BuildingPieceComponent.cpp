// -----------------------------
//  建築のピース1つ(壁・床・階段)の形・編集の穴(壁は 3x3、床は 2x2 のマス)・見た目を持つ。
//  プレビューとガラスの壁は、ほかを全部描いた後にまとめて描く(DrawDeferredPreviews / DrawDeferredGlass)。
// -----------------------------

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Building/BuildingPieceComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/BuildConfig.h"
#include "system/C3DShape.h"
#include "system/BoxDrawer.h"
#include "system/CTexture.h"
#include "system/ShadowMap.h"
#include "system/TexturedBoxDrawer.h"
#include "system/renderer.h"

#include <vector>

#pragma endregion

// -----------------------------
//  テクスチャは「ステージ素材1枚」「建築素材1枚」の2枚だけを全ピースで使い回す。
//  壁/床/階段のどれも同じ画像を貼り、種類ごとに別テクスチャを持たない
//  (差し替えたい時はこの2ファイルを置き換えるだけで全体が変わる)。
//  読み込みは1度だけ行ってキャッシュする(ピース1つごとに個別ロードしない)。
// -----------------------------
namespace
{

constexpr const char* kStageTexturePath = "assets/texture/Stage_Common.png";
constexpr const char* kBuildTexturePath = "assets/texture/Build_Wood.png";

CTexture& GetStageTexture()
{
    static CTexture texture;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        texture.Load(std::string(kStageTexturePath));
    }
    return texture;
}

CTexture& GetBuildTexture()
{
    static CTexture texture;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        texture.Load(std::string(kBuildTexturePath));
    }
    return texture;
}

// このピースに貼るテクスチャと、それが建築素材(木)かどうか。
// texture が nullptr の時は読み込めていない＝単色描画へ落とす。
struct ResolvedPieceMaterial
{
    CTexture* texture = nullptr;
    bool isBuildMaterial = false;
};

// -----------------------------
//  Auto の時は isEditable で決める(編集できる壁/床 = 建築素材)。
// -----------------------------
ResolvedPieceMaterial ResolvePieceMaterial(BuildingMaterialKind kind, bool isEditable)
{
    ResolvedPieceMaterial resolved;
    resolved.isBuildMaterial = (kind == BuildingMaterialKind::Build)
        || (kind == BuildingMaterialKind::Auto && isEditable);
    CTexture& texture = resolved.isBuildMaterial ? GetBuildTexture() : GetStageTexture();
    resolved.texture = texture.GetSRV() ? &texture : nullptr;
    return resolved;
}

// ステージの石の絵(Stage_Common.png 650x670)は、大きさのそろわない四角が3x3並び、端の四角は途中で切れている。
// 1枚まるごと貼ると四角が長方形に見えるので、真ん中の四角(線の中心から線の中心まで)だけを1ピースに貼る。
// 建築の木の絵と同じく「1ピース(1グリッド) = 枠のある四角1つ」になる(2026-12-01 依頼者)。
constexpr float kStagePanelU0 = 195.5f / 650.0f;
constexpr float kStagePanelV0 = 213.5f / 670.0f;
constexpr float kStagePanelUSize = 252.0f / 650.0f;
constexpr float kStagePanelVSize = 253.0f / 670.0f;

// 絵の中の範囲(0〜1)を、石の絵の時だけ真ん中の四角の中の範囲へ置き換える。
void MapStagePanelUV(bool isBuildMaterial, Vector2& uvOffset, Vector2& uvScale)
{
    if (isBuildMaterial) {
        return;
    }
    uvOffset = Vector2(kStagePanelU0 + uvOffset.x * kStagePanelUSize, kStagePanelV0 + uvOffset.y * kStagePanelVSize);
    uvScale = Vector2(uvScale.x * kStagePanelUSize, uvScale.y * kStagePanelVSize);
}

// プレビュー(置ける時)に重ねる水色と、その半透明度。
const Color kPreviewTintColor(0.30f, 0.80f, 0.95f, 0.55f);
constexpr float kPreviewAlpha = 0.62f;

// 建築を構えている時、カーソルが当たっている同じ種類のピースに重ねる赤。
const Color kAimedTintColor(0.92f, 0.20f, 0.15f, 0.45f);

// 太陽に背を向けた面の暗さ(建築の木のみ)。1.0 で表と同じ明るさ。
constexpr float kBuildBackFaceShade = 0.55f;

// 編集モードのマス目印の大きさ(マスに対する割合)と、半透明度。
constexpr float kEditMarkerScaleWall = 0.78f;
constexpr float kEditMarkerAlpha = 0.55f;
// 使えない形を選んだ時の点滅(赤)。0.6 秒の間に 3 回点く。
constexpr float kDeniedFlashSeconds = 0.6f;
const Color kDeniedCellColor(0.95f, 0.20f, 0.18f, 0.95f);
// 迫る壁の板を止めた壁の点滅(黄色。0.8 秒で2回)。
constexpr float kStopFlashSeconds = 0.8f;
const Color kStopFlashTintColor(1.0f, 0.86f, 0.15f, 0.65f);
// 砲台の弾が当たった時の赤い光と、2発目からのひびの色(当たった数で濃くなる)。
constexpr float kShotFlashSeconds = 0.18f;
const Color kShotFlashTintColor(1.0f, 0.18f, 0.12f, 0.75f);
const Color kShotCrackTintColor(0.55f, 0.10f, 0.05f, 0.0f);   // a は当たった数で決める
constexpr float kShotCrackAlphaPerHit = 0.3f;
// 「壊せる」印(BREAKABLE)のステージのピースの色(仮。茶色がかった色で、壊せる物だと見分ける。
// docs/動く壁に乗る_仕様書.md §3。世界観の方針が決まるまでの仮の見た目)。
const Color kBreakableTintColor(0.62f, 0.38f, 0.20f, 0.45f);
// 練習場の目印の黄色(ゆっくり明るさが変わる)。濃さは使う所で分ける(docs/練習場と編集の直し_仕様書.md §3.3)。
//   置く所の目印(ピース全体) … 中くらい
//   開けるマス・編集していない時 … 薄く(壁の木目が見えるように)
//   開けるマス・編集中 … はっきり
constexpr float kHintGhostAlphaMin = 0.45f, kHintGhostAlphaMax = 0.80f;
constexpr float kHintCellFaintAlphaMin = 0.18f, kHintCellFaintAlphaMax = 0.40f;
constexpr float kHintCellStrongAlphaMin = 0.65f, kHintCellStrongAlphaMax = 0.95f;
Color HintCellColor(float pulse, float alphaMin, float alphaMax)
{
    const float wave = 0.5f + 0.5f * std::sin(pulse * 3.0f);
    return Color(1.0f, 0.86f, 0.15f, alphaMin + (alphaMax - alphaMin) * wave);
}

// 開けるマスの黄色。編集中に選んだマスも黄色のまま(選択の色で消さない): まだ = 点滅、選んだ = はっきり光ったまま。
Color EditHintCellColor(float pulse, bool editing, bool selected)
{
    if (!editing) {
        return HintCellColor(pulse, kHintCellFaintAlphaMin, kHintCellFaintAlphaMax);
    }
    return selected ? HintCellColor(pulse, kHintCellStrongAlphaMax, kHintCellStrongAlphaMax)
                    : HintCellColor(pulse, kHintCellFaintAlphaMax, kHintCellStrongAlphaMax);
}
Color WithAlpha(const Color& color, float alpha)
{
    return Color(color.x, color.y, color.z, alpha);
}

// 編集のマスの印は光を当てずに、決めた色のまま描く(2026-11-11 依頼者指摘: 壁の表と裏・床の上と下で色が違って見えた)。
// 素の色を黒にして、色はすべて自分で光る分で出す。透け具合(アルファ)はそのまま。
void DrawUnlitEditMarker(const Matrix4x4& world, const Color& color)
{
    BoxDrawerDrawEmissive(world, Color(0.0f, 0.0f, 0.0f, color.w), Color(color.x, color.y, color.z, 0.0f));
}

// リスポーンゾーンの目印を描くか(SetRespawnZoneOverlayVisible)。既定は描かない。
bool g_respawnZoneOverlayVisible = false;

// 半透明(ガラス)の壁。OnDraw で予約し、DrawDeferredGlass でまとめて描く。
std::vector<BuildingPieceComponent*> g_deferredGlass;
float g_glassAlpha = 0.22f;                                  // 面の濃さ
const Color kGlassFillColor(0.72f, 0.90f, 1.00f, 1.0f);      // 面の色(薄い水色)
const Color kGlassFrameColor(0.86f, 0.96f, 1.00f, 1.0f);     // 縁の色(面より明るく濃い)
constexpr float kGlassFrameWidth = 3.0f;                     // 縁の太さ

// 建築のプレビュー(置ける=水色 / 置けない=赤)。Fortnite のように、置いた時と同じ木目を「光る半透明」にして
// (明るい板は白く・暗い隙間は色で透ける)、細い縁を重ね、奥行きを書かずに最後にまとめて描く
// (2026-11-12 依頼者指定。練習の黄色い目印と重なっても見える)。濃さはここの値で変える。
std::vector<BuildingPieceComponent*> g_deferredPreview;
const Color kPreviewPlaceableColor(0.45f, 0.82f, 1.00f, 1.0f);
const Color kPreviewBlockedColor(1.00f, 0.30f, 0.25f, 1.0f);
constexpr float kPreviewHologramAlpha = 0.55f;   // 面の濃さ(白く光る板の所の不透明さ。隙間はその 35%)
constexpr float kPreviewHologramPivot = 0.45f;   // 木目のどの明るさから白く光らせるか(下げると白い所が増える)
constexpr float kPreviewFillAlpha = 0.16f;       // 木目が無い時の面の濃さ
constexpr float kPreviewFrameAlpha = 0.55f;      // 縁の濃さ
constexpr float kPreviewFrameWidth = 2.0f;       // 縁の太さ
// 練習の黄色い目印(置く所)を、動く壁などの物越しにも点滅で見せる(2026-12-07 依頼者「迫る壁が被っていて分からない」)。
// 普段の描き方に加えて、最後に奥行きを見ずに縁と薄い面を重ねる。点滅の間隔と濃さはここの値で変える。
std::vector<BuildingPieceComponent*> g_deferredHintXray;
constexpr float kHintXrayBlinkSeconds = 0.8f;    // 点滅の1回の長さ(前半だけ光る)
constexpr float kHintXrayFillAlpha = 0.22f;      // 物越しの面の濃さ
constexpr float kHintXrayFrameAlpha = 0.95f;     // 物越しの縁の濃さ
constexpr float kHintXrayFrameWidth = 4.0f;      // 物越しの縁の太さ

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  リスポーンゾーン(チェックポイント)の範囲を薄いワイヤーフレームで示す。
//  authoring 用の見た目で、Debug/Developだけで描く(Release=提出・録画用では呼ばれない)。
// -----------------------------
void DrawRespawnZoneWireframe(const Vector3& center, const Vector3& size, const Color& color)
{
    const float halfX = size.x * 0.5f;
    const float halfY = size.y * 0.5f;
    const float halfZ = size.z * 0.5f;
    const Vector3 corners[8] = {
        { center.x - halfX, center.y - halfY, center.z - halfZ }, { center.x + halfX, center.y - halfY, center.z - halfZ },
        { center.x + halfX, center.y - halfY, center.z + halfZ }, { center.x - halfX, center.y - halfY, center.z + halfZ },
        { center.x - halfX, center.y + halfY, center.z - halfZ }, { center.x + halfX, center.y + halfY, center.z - halfZ },
        { center.x + halfX, center.y + halfY, center.z + halfZ }, { center.x - halfX, center.y + halfY, center.z + halfZ },
    };
    constexpr int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7},
    };
    for (const auto& e : edges) {
        Segment seg(corners[e[0]], corners[e[1]]);
        seg.SetWidth(2.0f);
        seg.Draw(Matrix4x4::Identity, color);
    }
}

// -----------------------------
//  復活地点(respawnPoint)の目印。足元の十字 + 縦の柱 + 範囲の中心から柱の先への細い線。
//  数値を動かしただけでは場所が分からない(依頼者報告 9/14)ため、範囲と一緒に描く。Debug/Develop限定。
// -----------------------------
void DrawRespawnPointMarker(const Vector3& point, const Vector3& zoneCenter, const Color& color)
{
    // 足元の十字は地面(y=0)と同じ高さだと床に埋もれて見えないため、少し浮かせる。
    constexpr float kLift = 3.0f;
    constexpr float kPoleHeight = 150.0f;
    constexpr float kCrossHalf = 45.0f;
    const auto drawLine = [&color](const Vector3& a, const Vector3& b, float width) {
        Segment seg(a, b);
        seg.SetWidth(width);
        seg.Draw(Matrix4x4::Identity, color);
    };
    const Vector3 base = point + Vector3(0.0f, kLift, 0.0f);
    const Vector3 top = point + Vector3(0.0f, kPoleHeight, 0.0f);
    drawLine(base, top, 6.0f);
    drawLine(base + Vector3(-kCrossHalf, 0.0f, 0.0f), base + Vector3(kCrossHalf, 0.0f, 0.0f), 6.0f);
    drawLine(base + Vector3(0.0f, 0.0f, -kCrossHalf), base + Vector3(0.0f, 0.0f, kCrossHalf), 6.0f);
    // 柱の先の小さな菱形(遠くからでも「点」ではなく目印に見えるように)。
    constexpr float kTip = 18.0f;
    drawLine(top + Vector3(-kTip, 0.0f, 0.0f), top + Vector3(0.0f, kTip, 0.0f), 6.0f);
    drawLine(top + Vector3(0.0f, kTip, 0.0f), top + Vector3(kTip, 0.0f, 0.0f), 6.0f);
    drawLine(top + Vector3(kTip, 0.0f, 0.0f), top + Vector3(0.0f, -kTip, 0.0f), 6.0f);
    drawLine(top + Vector3(0.0f, -kTip, 0.0f), top + Vector3(-kTip, 0.0f, 0.0f), 6.0f);
    drawLine(zoneCenter, top, 2.0f);
}
#endif

}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void BuildingPieceComponent::SetPlacement(const BuildingPiecePlacement& placement)
{
    m_placement = placement;
    SetSize(placement.size);

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    // Stairsは設置面に対してローカルZ+方向へ45度立ち上がるランプとして扱う。
    // ピッチを先に適用してからyawで向きを揃えることで、傾斜のまま4方向へ向けられる。
    const float pitch = (placement.type == BuildingType::Stairs) ? -std::atan(placement.StairsSlope()) : 0.0f;   // ふだん 45 度。試しの壁の高さでは緩くなる

    owner->GetTransform().SetPosition(placement.position);
    owner->GetTransform().SetRotation(Vector3(pitch, static_cast<float>(placement.yawQuarterTurns) * PI * 0.5f, 0.0f));
}

void BuildingPieceComponent::SetType(BuildingType type)
{
    m_placement.type = type;
}

void BuildingPieceComponent::SetSize(const Vector3& size)
{
    m_placement.size.x = std::max(1.0f, size.x);
    m_placement.size.y = std::max(1.0f, size.y);
    m_placement.size.z = std::max(1.0f, size.z);
    if (m_placement.type == BuildingType::Wall) {
        m_placement.gridSize = std::max(m_placement.size.x, m_placement.size.y);
        m_placement.wallThickness = m_placement.size.z;
    }
    else {
        m_placement.gridSize = std::max(m_placement.size.x, m_placement.size.z);
        m_placement.wallThickness = m_placement.size.y;
    }
}

void BuildingPieceComponent::SetColor(const Color& color)
{
    m_color = color;
}

void BuildingPieceComponent::SetMaterialKind(BuildingMaterialKind kind)
{
    m_materialKind = kind;
}

void BuildingPieceComponent::SetPreviewStyle(BuildingPreviewStyle style)
{
    m_previewStyle = style;
}

void BuildingPieceComponent::SetAimed(bool aimed)
{
    m_isAimed = aimed;
}

void BuildingPieceComponent::SetPreview(bool preview)
{
    m_isPreview = preview;
}

void BuildingPieceComponent::SetWallCells(const std::array<bool, 9>& wallCells)
{
    m_placement.wallCells = wallCells;
}

void BuildingPieceComponent::ResetWallCells()
{
    m_placement.wallCells = {
        true, true, true,
        true, true, true,
        true, true, true
    };
}

void BuildingPieceComponent::SetFloorCells(const std::array<bool, 4>& floorCells)
{
    m_placement.floorCells = floorCells;
}

void BuildingPieceComponent::ResetFloorCells()
{
    m_placement.floorCells = {
        true, true,
        true, true
    };
}

void BuildingPieceComponent::SetEditOverlayVisible(bool visible)
{
    m_showEditOverlay = visible;
}

void BuildingPieceComponent::SetSelectedEditCells(const std::array<bool, 9>& selectedCells)
{
    m_selectedEditCells = selectedCells;
}

void BuildingPieceComponent::FlashDeniedEditCells(const std::array<bool, 9>& cells)
{
    m_deniedEditCells = cells;
    m_deniedFlashSeconds = kDeniedFlashSeconds;
}

void BuildingPieceComponent::SetHintCells(const std::array<bool, 9>& cells, bool active)
{
    m_hintCells = cells;
    m_hintActive = active;
}

void BuildingPieceComponent::FlashStopHighlight()
{
    m_stopFlashSeconds = kStopFlashSeconds;
}

int BuildingPieceComponent::AddShotHit()
{
    ++m_shotHits;
    m_shotFlashSeconds = kShotFlashSeconds;
    return m_shotHits;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void BuildingPieceComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(m_placement.size.x, m_placement.size.y, m_placement.size.z);
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void BuildingPieceComponent::OnUpdate(uint64_t deltatime)
{
    // 使えない形の点滅の残り時間だけ進める。
    if (m_deniedFlashSeconds > 0.0f) {
        m_deniedFlashSeconds = std::max(0.0f, m_deniedFlashSeconds - static_cast<float>(deltatime) / 1000000.0f);
    }
    if (m_stopFlashSeconds > 0.0f) {
        m_stopFlashSeconds = std::max(0.0f, m_stopFlashSeconds - static_cast<float>(deltatime) / 1000000.0f);
    }
    if (m_shotFlashSeconds > 0.0f) {
        m_shotFlashSeconds = std::max(0.0f, m_shotFlashSeconds - static_cast<float>(deltatime) / 1000000.0f);
    }
    // 目印・ホログラムの明るさの揺れ。
    m_hintPulse += static_cast<float>(deltatime) / 1000000.0f;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void BuildingPieceComponent::SetRespawnZoneOverlayVisible(bool visible)
{
    g_respawnZoneOverlayVisible = visible;
}

void BuildingPieceComponent::SetGlassAlpha(float alpha)
{
    g_glassAlpha = std::clamp(alpha, 0.0f, 1.0f);
}

float BuildingPieceComponent::GetGlassAlpha()
{
    return g_glassAlpha;
}

// -----------------------------
//  半透明(ガラス)の壁をまとめて描く。奥行きは比べるが書かないので、ガラス同士・
//  向こう側の物が消えない。面(薄い水色)の上に、縁(明るい枠)を重ねて「板がある」と分かるようにする。
// -----------------------------
void BuildingPieceComponent::DrawDeferredGlass()
{
    if (g_deferredGlass.empty()) {
        return;
    }
    Renderer::SetDepthReadOnly();
    for (BuildingPieceComponent* piece : g_deferredGlass) {
        GameObject* owner = piece ? piece->GetGameObject() : nullptr;
        if (!owner || !piece->m_box) {
            continue;
        }
        const Matrix4x4 world = owner->GetTransform().GetWorldMatrix();
        const Vector3 size(std::max(1.0f, piece->m_placement.size.x), std::max(1.0f, piece->m_placement.size.y),
            std::max(1.0f, piece->m_placement.size.z));
        // 建築のカーソルが当たっている時は、普通の壁と同じく赤く見せる。
        const Color fillBase = piece->m_isAimed ? Color(0.95f, 0.35f, 0.30f, 1.0f) : kGlassFillColor;
        piece->m_box->SetSize(size.x, size.y, size.z);
        piece->m_box->Draw(world, Color(fillBase.x, fillBase.y, fillBase.z, g_glassAlpha));

        // 縁(上下・左右の4本)。面より少しだけ厚くして、面の外側に描く。
        const float frameAlpha = std::min(1.0f, g_glassAlpha * 2.6f + 0.15f);
        const Color frameColor(kGlassFrameColor.x, kGlassFrameColor.y, kGlassFrameColor.z, frameAlpha);
        const float w = std::min(kGlassFrameWidth, std::min(size.x, size.y) * 0.5f);
        const float depth = size.z + 0.6f;
        Box horizontal(size.x, w, depth);
        Box vertical(w, size.y, depth);
        horizontal.Draw(Matrix4x4::CreateTranslation(0.0f, (size.y - w) * 0.5f, 0.0f) * world, frameColor);
        horizontal.Draw(Matrix4x4::CreateTranslation(0.0f, -(size.y - w) * 0.5f, 0.0f) * world, frameColor);
        vertical.Draw(Matrix4x4::CreateTranslation((size.x - w) * 0.5f, 0.0f, 0.0f) * world, frameColor);
        vertical.Draw(Matrix4x4::CreateTranslation(-(size.x - w) * 0.5f, 0.0f, 0.0f) * world, frameColor);
    }
    Renderer::SetDepthEnable(true);
    g_deferredGlass.clear();
}

// -----------------------------
//  建築のプレビューをまとめて描く。奥行きは比べるが書かないので、後ろの目印・ピースが透けて見える。
//  薄い面の上に、縁と中の線(壁は 3x3、床は 2x2 のマスの区切り)を光を当てずに重ねる。
//  ガラスの壁と一緒に、GameObject を全部描いた後(GameScene::OnDrawAfterGameObjects・エディタの RenderWorldInto)で呼ぶ。
// -----------------------------
void BuildingPieceComponent::DrawDeferredPreviews()
{
    Renderer::SetDepthReadOnly();
    for (BuildingPieceComponent* piece : g_deferredPreview) {
        GameObject* owner = piece ? piece->GetGameObject() : nullptr;
        if (!owner || !piece->m_box) {
            continue;
        }
        const BuildingPiecePlacement& p = piece->m_placement;
        const Matrix4x4 world = owner->GetTransform().GetWorldMatrix();
        // 階段は 45 度傾けて描くので、斜面の長さは足場の奥行きを cos45 で割った長さ(普段の描き方と同じ)。
        const float depth = (p.type == BuildingType::Stairs) ? p.size.z / std::cos(std::atan(p.StairsSlope())) : p.size.z;
        // 既存のピースと同じ位置に出る時に面が重ならないよう、普段のプレビューと同じだけ少し膨らませる。
        constexpr float kInflate = 2.0f;
        const Vector3 size(std::max(1.0f, p.size.x) + kInflate, std::max(1.0f, p.size.y) + kInflate,
            std::max(1.0f, depth) + kInflate);
        const bool blocked = piece->m_previewStyle == BuildingPreviewStyle::Blocked;
        const Color base = blocked ? kPreviewBlockedColor : kPreviewPlaceableColor;

        // 面は Fortnite のプレビューのように、置いた時と同じ木目を「光る半透明」にする
        // (2026-11-12 依頼者指定・参考画像: 板の明るい所は白く光り、暗い隙間は水色で透ける)。
        // 光を当てないので、日なた・日かげやエディタでも同じ見え方。置けない時は赤。
        const ResolvedPieceMaterial material = ResolvePieceMaterial(piece->m_materialKind, p.isEditable);
        if (material.texture) {
            TexturedBoxDrawParams params;
            params.hologram = true;
            params.hologramPivot = kPreviewHologramPivot;
            params.tint = Color(base.x, base.y, base.z, 1.0f);
            MapStagePanelUV(material.isBuildMaterial, params.uvOffset, params.uvScale);
            TexturedBoxDrawerDraw(Matrix4x4::CreateScale(size.x, size.y, size.z) * world,
                Color(1.0f, 1.0f, 1.0f, kPreviewHologramAlpha), *material.texture, params);
        }
        else {
            piece->m_box->SetSize(size.x, size.y, size.z);
            piece->m_box->Draw(world, Color(base.x, base.y, base.z, kPreviewFillAlpha));
        }

        // 板の一番薄い向きを厚みとし、残りの2つの向き(板の面)に縁と中の線を引く。
        // 壁 = 横(x)・縦(y)、床と階段 = 横(x)・奥(z)。
        const bool thinY = size.y <= size.z;
        const float spanA = size.x;                  // 面の1つ目の向き(いつも x)
        const float spanB = thinY ? size.z : size.y; // 面の2つ目の向き
        const float thick = (thinY ? size.y : size.z) + 0.6f;
        const auto drawLine = [&](float offsetA, float offsetB, bool alongA, float width, float alpha) {
            const float lenA = alongA ? spanA : width;
            const float lenB = alongA ? width : spanB;
            const Matrix4x4 scale = thinY
                ? Matrix4x4::CreateScale(lenA, thick, lenB)
                : Matrix4x4::CreateScale(lenA, lenB, thick);
            const Matrix4x4 offset = thinY
                ? Matrix4x4::CreateTranslation(offsetA, 0.0f, offsetB)
                : Matrix4x4::CreateTranslation(offsetA, offsetB, 0.0f);
            DrawUnlitEditMarker(scale * offset * world, Color(base.x, base.y, base.z, alpha));
        };
        const float fw = std::min(kPreviewFrameWidth, std::min(spanA, spanB) * 0.5f);
        drawLine(0.0f, (spanB - fw) * 0.5f, true, fw, kPreviewFrameAlpha);
        drawLine(0.0f, -(spanB - fw) * 0.5f, true, fw, kPreviewFrameAlpha);
        drawLine((spanA - fw) * 0.5f, 0.0f, false, fw, kPreviewFrameAlpha);
        drawLine(-(spanA - fw) * 0.5f, 0.0f, false, fw, kPreviewFrameAlpha);

    }
    Renderer::SetDepthEnable(true);
    g_deferredPreview.clear();

    // 練習の黄色い目印を物越しに(奥行きを見ずに)点滅で重ねる。
    if (!g_deferredHintXray.empty()) {
        Renderer::SetDepthEnable(false);
        const Color hint(1.0f, 0.86f, 0.15f, 1.0f);
        for (BuildingPieceComponent* piece : g_deferredHintXray) {
            GameObject* owner = piece ? piece->GetGameObject() : nullptr;
            if (!owner || !piece->m_box) {
                continue;
            }
            if (std::fmod(piece->m_hintPulse, kHintXrayBlinkSeconds) > kHintXrayBlinkSeconds * 0.5f) {
                continue;   // 点滅の消えている方
            }
            const BuildingPiecePlacement& p = piece->m_placement;
            const Matrix4x4 world = owner->GetTransform().GetWorldMatrix();
            const float depth = (p.type == BuildingType::Stairs) ? p.size.z / std::cos(std::atan(p.StairsSlope())) : p.size.z;
            const Vector3 size(std::max(1.0f, p.size.x), std::max(1.0f, p.size.y), std::max(1.0f, depth));
            DrawUnlitEditMarker(Matrix4x4::CreateScale(size.x, size.y, size.z) * world,
                Color(hint.x, hint.y, hint.z, kHintXrayFillAlpha));
            const bool thinY = size.y <= size.z;
            const float spanA = size.x;
            const float spanB = thinY ? size.z : size.y;
            const float thick = (thinY ? size.y : size.z) + 0.6f;
            const float fw = std::min(kHintXrayFrameWidth, std::min(spanA, spanB) * 0.5f);
            const auto drawLine = [&](float offsetA, float offsetB, bool alongA) {
                const float lenA = alongA ? spanA : fw;
                const float lenB = alongA ? fw : spanB;
                const Matrix4x4 scale = thinY ? Matrix4x4::CreateScale(lenA, thick, lenB) : Matrix4x4::CreateScale(lenA, lenB, thick);
                const Matrix4x4 offset = thinY ? Matrix4x4::CreateTranslation(offsetA, 0.0f, offsetB)
                                               : Matrix4x4::CreateTranslation(offsetA, offsetB, 0.0f);
                DrawUnlitEditMarker(scale * offset * world, Color(hint.x, hint.y, hint.z, kHintXrayFrameAlpha));
            };
            drawLine(0.0f, (spanB - fw) * 0.5f, true);
            drawLine(0.0f, -(spanB - fw) * 0.5f, true);
            drawLine((spanA - fw) * 0.5f, 0.0f, false);
            drawLine(-(spanA - fw) * 0.5f, 0.0f, false);
        }
        Renderer::SetDepthEnable(true);
        g_deferredHintXray.clear();
    }
}

void BuildingPieceComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_box) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    if (m_placement.isRespawnZone) {
        // 当たり判定・見た目の対象ではない authoring 用の範囲。実際の判定は
        // GameScene::UpdateRespawnZones が m_placement の position/size を直接見る。
#if GAME_ENABLE_DEBUG_UI
        if (!g_respawnZoneOverlayVisible) {
            return;   // GameView・通常のゲーム画面では描かない(SceneView だけ)
        }
        // Yaw が 90°/270° の時は横幅と奥行きが入れ替わる(判定 GameScene::UpdateRespawnZones と同じ)。
        Vector3 zoneSize = m_placement.size;
        if ((std::abs(m_placement.yawQuarterTurns) % 2) != 0) {
            std::swap(zoneSize.x, zoneSize.z);
        }
        // 色: 範囲=紫 / 復活地点=緑。エディタのグリッド(水色)・選択マス(黄)と見分けるため(9/14 依頼者と合意)。
        DrawRespawnZoneWireframe(m_placement.position, zoneSize, Color(0.78f, 0.40f, 1.00f, 0.95f));
        DrawRespawnPointMarker(m_placement.respawnPoint, m_placement.position, Color(0.25f, 1.00f, 0.40f, 1.0f));
#endif
        return;
    }

    // 半透明(ガラス)のステージの壁は、ここでは予約だけして後でまとめて描く。影は落とさない。
    if (m_placement.isGlass && !m_isPreview && !m_placement.isEditable) {
        if (!ShadowMap::IsInPass()) {
            g_deferredGlass.push_back(this);
        }
        return;
    }

    // 建築のプレビュー(置ける・置けない)も後でまとめて薄く描く。影は落とさない。練習の黄色い目印(Hint)は今までどおり。
    if (m_isPreview && m_previewStyle != BuildingPreviewStyle::Hint) {
        if (!ShadowMap::IsInPass()) {
            g_deferredPreview.push_back(this);
        }
        return;
    }

    // 練習の黄色い目印は、普段どおり描いたうえで、物越しにも見せる分を最後に重ねる(DrawDeferredPreviews)。
    if (m_isPreview && m_previewStyle == BuildingPreviewStyle::Hint && !ShadowMap::IsInPass()) {
        g_deferredHintXray.push_back(this);
    }

    // プレビュー(半透明)は、置けない所(既存のピースと同じ位置)にも赤で出る。面がぴったり重なると
    // 奥行きの取り合いで縞にちらつくので、プレビューだけ厚み方向を少し膨らませて既存の面より外側に描く。
    constexpr float kPreviewInflate = 2.0f;
    const float previewPad = m_isPreview ? kPreviewInflate : 0.0f;

    // このピースの素材(ステージの石 or 建築の木)と、上から混ぜる色。
    //  プレビュー(置ける)   … 置いた時のテクスチャ + 半透明の水色
    //  カーソルが当たっている … 赤(何があるか分かるようテクスチャは残す)
    // 置けないプレビューだけは今までどおりテクスチャ無しの赤い板で描く。
    const ResolvedPieceMaterial material = ResolvePieceMaterial(m_materialKind, m_placement.isEditable);
    const bool isBlockedPreview = m_isPreview && (m_previewStyle == BuildingPreviewStyle::Blocked);
    CTexture* pieceTexture = isBlockedPreview ? nullptr : material.texture;
    const float pieceAlpha = m_isPreview ? kPreviewAlpha : 1.0f;

    // 迫る壁の板を止めた時の黄色い点滅(0.4 秒ごとに前半だけ光る = 2回)。
    const bool stopFlashOn = m_stopFlashSeconds > 0.0f && std::fmod(m_stopFlashSeconds, 0.4f) > 0.2f;
    const auto makeDrawParams = [&](const Vector2& uvOffset, const Vector2& uvScale) {
        TexturedBoxDrawParams params;
        params.uvOffset = uvOffset;
        params.uvScale = uvScale;
        MapStagePanelUV(material.isBuildMaterial, params.uvOffset, params.uvScale);
        params.shadeBackFace = material.isBuildMaterial;
        params.backFaceShade = kBuildBackFaceShade;
        if (m_isPreview && m_previewStyle == BuildingPreviewStyle::Hint) {
            params.tint = HintCellColor(m_hintPulse, kHintGhostAlphaMin, kHintGhostAlphaMax);
        }
        else if (m_isPreview) {
            params.tint = kPreviewTintColor;
        }
        else if (m_shotFlashSeconds > 0.0f) {
            params.tint = kShotFlashTintColor;
        }
        else if (stopFlashOn) {
            params.tint = kStopFlashTintColor;
        }
        else if (m_isAimed) {
            params.tint = kAimedTintColor;
        }
        else if (m_shotHits >= 2) {
            Color crack = kShotCrackTintColor;
            crack.w = std::min(0.85f, kShotCrackAlphaPerHit * static_cast<float>(m_shotHits));
            params.tint = crack;
        }
        // 編集できる(木目の)ステージのピースは、壊せても茶色を混ぜない(建築と同じ見た目にする。チュートリアル2 の壊す練習の壁。2026-12-07)。
        else if (m_placement.isBreakable && !m_isPlayerPlaced && !m_placement.isEditable) {
            params.tint = kBreakableTintColor;
        }
        else if (m_customTint.w > 0.0f) {
            params.tint = m_customTint;
        }
        if (m_glowPanel) {
            // 光る板は貼る範囲を絵全体(0〜1)にして、その中を 3x3 マスとして色を決める。
            params.uvOffset = Vector2(0.0f, 0.0f);
            params.uvScale = Vector2(1.0f, 1.0f);
            params.glow = true;
            params.glowOpenMask = m_glowOpenMask;
            params.glowCoreColor = m_glowCoreColor;
            params.glowEdgeColor = m_glowEdgeColor;
            params.glowEdgeWidth = m_glowEdgeWidth;
        }
        return params;
    };
    const Color pieceDrawColor(1.0f, 1.0f, 1.0f, pieceAlpha);

    if (!m_placement.isEditable) {
        // ステージ用のただの壁/Floor/Stairsは、3x3分割せず継ぎ目のない1つの箱として描画する。
        const Matrix4x4 ownerWorld = owner->GetTransform().GetWorldMatrix();

        // Stairsは45度傾けて描画するため、footprint(size.z)そのままだと斜面が短く見える。
        // 実際に描く箱の奥行きをcos45度分だけ伸ばし、footprint(判定用サイズ)は変えない。
        const float drawDepth = (m_placement.type == BuildingType::Stairs)
            ? m_placement.size.z / std::cos(std::atan(m_placement.StairsSlope()))
            : m_placement.size.z;

        // 壁/床/階段のどれも同じ1枚のテクスチャを貼る(ステージ素材 or 建築素材)。
        if (pieceTexture) {
            const Matrix4x4 scale = Matrix4x4::CreateScale(
                std::max(1.0f, m_placement.size.x) + previewPad,
                std::max(1.0f, m_placement.size.y) + previewPad,
                std::max(1.0f, drawDepth) + previewPad);
            TexturedBoxDrawerDraw(
                scale * ownerWorld,
                pieceDrawColor,
                *pieceTexture,
                makeDrawParams(Vector2(0.0f, 0.0f), Vector2(1.0f, 1.0f)));
            return;
        }

        m_box->SetSize(
            std::max(1.0f, m_placement.size.x) + previewPad,
            std::max(1.0f, m_placement.size.y) + previewPad,
            std::max(1.0f, drawDepth) + previewPad);
        m_box->Draw(ownerWorld, m_color);
        return;
    }

    const Matrix4x4 ownerWorld = owner->GetTransform().GetWorldMatrix();

    // 編集できる壁/床も、マス(3x3 / 2x2)ごとに同じテクスチャの対応する部分を貼って
    // 「1枚の板」に見せる。編集モード中もテクスチャは貼ったまま、上から水色の目印を重ねる。
    CTexture* cellTexture = pieceTexture;

    // マスの隙間。単色の時はマスの区切りを見せるため広め、テクスチャの時は1枚の板に
    // 見せるためほぼ詰める(0にすると隣のマスと面が完全に重なってちらつくため残す)。
    const float cellGap = cellTexture ? 0.5f : 2.0f;

    // まだ1マスも抜いていないピースは、マスに分けず継ぎ目のない1つの箱として描く
    // (テクスチャが1枚の板に見え、描画回数も9回/4回→1回になる)。
    // 編集モード中はマスごとの目印を出すので、この短縮は使わない。
    if (cellTexture && !m_showEditOverlay && !m_hintActive) {
        const bool isWall = (m_placement.type != BuildingType::Floor);
        const bool isIntact = isWall
            ? std::all_of(m_placement.wallCells.begin(), m_placement.wallCells.end(), [](bool on) { return on; })
            : std::all_of(m_placement.floorCells.begin(), m_placement.floorCells.end(), [](bool on) { return on; });
        if (isIntact) {
            const Matrix4x4 scale = Matrix4x4::CreateScale(
                std::max(1.0f, m_placement.size.x) + previewPad,
                std::max(1.0f, m_placement.size.y) + previewPad,
                std::max(1.0f, m_placement.size.z) + previewPad);
            TexturedBoxDrawerDraw(
                scale * ownerWorld,
                pieceDrawColor,
                *cellTexture,
                makeDrawParams(Vector2(0.0f, 0.0f), Vector2(1.0f, 1.0f)));
            return;
        }
    }

    if (m_placement.type == BuildingType::Floor) {
        const float cellWidth = std::max(1.0f, m_placement.size.x * 0.5f);
        const float cellDepth = std::max(1.0f, m_placement.size.z * 0.5f);
        const float drawWidth = std::max(1.0f, cellWidth - cellGap);
        const float drawHeight = std::max(1.0f, m_placement.size.y) + previewPad;
        const float drawDepth = std::max(1.0f, cellDepth - cellGap);

        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 2; ++column) {
                const int cellIndex = row * 2 + column;
                // 穴のマスは形を描かない。ただし編集中(選んである穴が見えるように)と目印の時は、印だけ描く。
                const bool cellOn = m_placement.floorCells[cellIndex];
                const bool hintOn = m_hintActive && m_hintCells[cellIndex] && cellOn;   // 開け終わったマスは目印を消す
                if (!cellOn && !m_showEditOverlay && !hintOn) {
                    continue;
                }

                const float localX = (static_cast<float>(column) - 0.5f) * cellWidth;
                const float localZ = (0.5f - static_cast<float>(row)) * cellDepth;
                const Matrix4x4 cellWorld =
                    Matrix4x4::CreateTranslation(localX, 0.0f, localZ) * ownerWorld;

                if (!cellOn) {
                    // 穴: 形は描かない(下の印だけ)。
                }
                else if (cellTexture) {
                    // テクスチャの左右半分・手前奥半分をマスへ割り当てる(2x2)。
                    const Matrix4x4 cellScale = Matrix4x4::CreateScale(drawWidth, drawHeight, drawDepth);
                    TexturedBoxDrawerDraw(
                        cellScale * cellWorld,
                        pieceDrawColor,
                        *cellTexture,
                        makeDrawParams(
                            Vector2(static_cast<float>(column) * 0.5f, static_cast<float>(row) * 0.5f),
                            Vector2(0.5f, 0.5f)));
                }
                else {
                    m_box->SetSize(drawWidth, drawHeight, drawDepth);
                    m_box->Draw(cellWorld, m_color);
                }

                if ((m_showEditOverlay || hintOn) && !ShadowMap::IsInPass()) {
                    // 編集モードの目印。マスの素材(テクスチャ)は残したまま、その上へ
                    // 半透明の水色(選択したマスはうすい灰色)をマスいっぱい近くまで重ねる。
                    // 上下どちらから見ても分かるよう両面に出す。練習場の「ここを開けよう」は黄色。
                    constexpr float kEditOverlaySurfaceGap = 0.5f;
                    constexpr float kEditMarkerHeight = 2.0f;

                    const bool deniedOn = m_deniedFlashSeconds > 0.0f && m_deniedEditCells[cellIndex]
                        && std::fmod(m_deniedFlashSeconds, 0.2f) > 0.1f;
                    const bool selectedOn = m_showEditOverlay && m_selectedEditCells[cellIndex];
                    const Color baseColor = deniedOn ? kDeniedCellColor
                        : hintOn ? EditHintCellColor(m_hintPulse, m_showEditOverlay, selectedOn)
                        : selectedOn ? m_selectedCellColor
                        : m_editCellColor;
                    const Color drawColor = WithAlpha(baseColor, hintOn && !deniedOn ? baseColor.w : kEditMarkerAlpha);
                    const float markerWidth = std::max(1.0f, drawWidth * kEditMarkerScaleWall);
                    const float markerDepth = std::max(1.0f, drawDepth * kEditMarkerScaleWall);

                    const auto drawFloorMarker = [&](float sideSign) {
                        const float surfaceY = sideSign * drawHeight * 0.5f;
                        const float centerY = surfaceY + sideSign * (kEditOverlaySurfaceGap + kEditMarkerHeight * 0.5f);
                        const Matrix4x4 markerWorld =
                            Matrix4x4::CreateTranslation(localX, centerY, localZ) * ownerWorld;

                        DrawUnlitEditMarker(Matrix4x4::CreateScale(markerWidth, kEditMarkerHeight, markerDepth) * markerWorld, drawColor);
                    };

                    drawFloorMarker(1.0f);
                    drawFloorMarker(-1.0f);
                }
            }
        }
        return;
    }

    const float cellWidth = std::max(1.0f, m_placement.size.x / 3.0f);
    const float cellHeight = std::max(1.0f, m_placement.size.y / 3.0f);
    const float drawWidth = std::max(1.0f, cellWidth - cellGap);
    const float drawHeight = std::max(1.0f, cellHeight - cellGap);
    const float drawDepth = std::max(1.0f, m_placement.size.z) + previewPad;

    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int cellIndex = row * 3 + column;
            // 穴のマスは形を描かない。ただし編集中(選んである穴が見えるように)と目印の時は、印だけ描く。
            const bool cellOn = m_placement.wallCells[cellIndex];
            const bool hintOn = m_hintActive && m_hintCells[cellIndex] && cellOn;   // 開け終わったマスは目印を消す
            if (!cellOn && !m_showEditOverlay && !hintOn) {
                continue;
            }

            const float localX = (static_cast<float>(column) - 1.0f) * cellWidth;
            const float localY = (1.0f - static_cast<float>(row)) * cellHeight;
            const Matrix4x4 cellWorld =
                Matrix4x4::CreateTranslation(localX, localY, 0.0f) * ownerWorld;

            if (!cellOn) {
                // 穴: 形は描かない(下の印だけ)。
            }
            else if (cellTexture) {
                // 1枚のテクスチャを3x3のマスへ割り当て、編集で抜いたマスだけが欠けて見えるようにする。
                constexpr float kCellUV = 1.0f / 3.0f;
                const Matrix4x4 cellScale = Matrix4x4::CreateScale(drawWidth, drawHeight, drawDepth);
                TexturedBoxDrawerDraw(
                    cellScale * cellWorld,
                    pieceDrawColor,
                    *cellTexture,
                    makeDrawParams(
                        Vector2(static_cast<float>(column) * kCellUV, static_cast<float>(row) * kCellUV),
                        Vector2(kCellUV, kCellUV)));
            }
            else {
                m_box->SetSize(drawWidth, drawHeight, drawDepth);
                m_box->Draw(cellWorld, m_color);
            }

            if ((m_showEditOverlay || hintOn) && !ShadowMap::IsInPass()) {
                // 編集モードの目印。マスの素材(テクスチャ)はそのまま見せて、その上へ
                // 半透明の水色(なぞって選んだマスはうすい灰色)をマスの約8割の大きさで重ねる。
                // 厚みを少し足して、壁の表からも裏からも見えるようにする。
                constexpr float kEditMarkerDepthBias = 2.0f;

                const bool deniedOn = m_deniedFlashSeconds > 0.0f && m_deniedEditCells[cellIndex]
                    && std::fmod(m_deniedFlashSeconds, 0.2f) > 0.1f;
                const bool selectedOn = m_showEditOverlay && m_selectedEditCells[cellIndex];
                const Color baseColor = deniedOn ? kDeniedCellColor
                    : hintOn ? EditHintCellColor(m_hintPulse, m_showEditOverlay, selectedOn)
                    : selectedOn ? m_selectedCellColor
                    : m_editCellColor;
                const Color drawColor = WithAlpha(baseColor, hintOn && !deniedOn ? baseColor.w : kEditMarkerAlpha);
                const float markerWidth = std::max(1.0f, drawWidth * kEditMarkerScaleWall);
                const float markerHeight = std::max(1.0f, drawHeight * kEditMarkerScaleWall);

                DrawUnlitEditMarker(Matrix4x4::CreateScale(markerWidth, markerHeight, drawDepth + kEditMarkerDepthBias) * cellWorld, drawColor);
            }
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void BuildingPieceComponent::OnShutdown()
{
    g_deferredGlass.erase(std::remove(g_deferredGlass.begin(), g_deferredGlass.end(), this), g_deferredGlass.end());
    g_deferredPreview.erase(std::remove(g_deferredPreview.begin(), g_deferredPreview.end(), this), g_deferredPreview.end());
    g_deferredHintXray.erase(std::remove(g_deferredHintXray.begin(), g_deferredHintXray.end(), this), g_deferredHintXray.end());
    m_box.reset();
}
