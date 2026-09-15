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
#include "system/CTexture.h"
#include "system/ShadowMap.h"
#include "system/TexturedBoxDrawer.h"

#pragma endregion

// -----------------------------
//  PlainWall/PlainFloorの正式テクスチャ。全ピースで共有するため、
//  ここで1度だけ読み込んでキャッシュする(ピース1つごとに個別ロードしない)。
// -----------------------------
namespace
{

constexpr const char* kPlainWallTexturePath = "assets/texture/Stage_PlainWall.png";
constexpr const char* kPlainFloorTexturePath = "assets/texture/Stage_PlainFloor.png";

CTexture& GetPlainWallTexture()
{
    static CTexture texture;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        texture.Load(std::string(kPlainWallTexturePath));
    }
    return texture;
}

CTexture& GetPlainFloorTexture()
{
    static CTexture texture;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        texture.Load(std::string(kPlainFloorTexturePath));
    }
    return texture;
}

// リスポーンゾーンの目印を描くか(SetRespawnZoneOverlayVisible)。既定は描かない。
bool g_respawnZoneOverlayVisible = false;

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
    const float pitch = (placement.type == BuildingType::Stairs) ? -PI * 0.25f : 0.0f;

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
    // 壁・床の仮ピースは今の段階では自動更新しない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void BuildingPieceComponent::SetRespawnZoneOverlayVisible(bool visible)
{
    g_respawnZoneOverlayVisible = visible;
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

    // プレビュー(半透明)は、置けない所(既存のピースと同じ位置)にも赤で出る。面がぴったり重なると
    // 奥行きの取り合いで縞にちらつくので、プレビューだけ厚み方向を少し膨らませて既存の面より外側に描く。
    constexpr float kPreviewInflate = 2.0f;
    const float previewPad = m_isPreview ? kPreviewInflate : 0.0f;

    if (!m_placement.isEditable) {
        // ステージ用のただの壁/Floor/Stairsは、3x3分割せず継ぎ目のない1つの箱として描画する。
        const Matrix4x4 ownerWorld = owner->GetTransform().GetWorldMatrix();

        // Stairsは45度傾けて描画するため、footprint(size.z)そのままだと斜面が短く見える。
        // 実際に描く箱の奥行きをcos45度分だけ伸ばし、footprint(判定用サイズ)は変えない。
        const float drawDepth = (m_placement.type == BuildingType::Stairs)
            ? m_placement.size.z / std::cos(PI * 0.25f)
            : m_placement.size.z;

        // PlainWall/PlainFloorは正式なステージテクスチャを実際に貼って描画する
        // (Stairsは今回のステージで未使用のため、これまで通り単色で描く)。
        CTexture* plainTexture = nullptr;
        if (m_placement.type == BuildingType::Wall) {
            plainTexture = &GetPlainWallTexture();
        }
        else if (m_placement.type == BuildingType::Floor) {
            plainTexture = &GetPlainFloorTexture();
        }

        if (plainTexture && plainTexture->GetSRV()) {
            const Matrix4x4 scale = Matrix4x4::CreateScale(
                std::max(1.0f, m_placement.size.x) + previewPad,
                std::max(1.0f, m_placement.size.y) + previewPad,
                std::max(1.0f, drawDepth) + previewPad);
            TexturedBoxDrawerDraw(scale * ownerWorld, Color(1.0f, 1.0f, 1.0f, 1.0f), *plainTexture);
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

    if (m_placement.type == BuildingType::Floor) {
        const float cellWidth = std::max(1.0f, m_placement.size.x * 0.5f);
        const float cellDepth = std::max(1.0f, m_placement.size.z * 0.5f);
        const float drawWidth = std::max(1.0f, cellWidth - 2.0f);
        const float drawHeight = std::max(1.0f, m_placement.size.y) + previewPad;
        const float drawDepth = std::max(1.0f, cellDepth - 2.0f);

        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 2; ++column) {
                const int cellIndex = row * 2 + column;
                if (!m_placement.floorCells[cellIndex]) {
                    continue;
                }

                const float localX = (static_cast<float>(column) - 0.5f) * cellWidth;
                const float localZ = (0.5f - static_cast<float>(row)) * cellDepth;
                const Matrix4x4 cellWorld =
                    Matrix4x4::CreateTranslation(localX, 0.0f, localZ) * ownerWorld;

                m_box->SetSize(drawWidth, drawHeight, drawDepth);
                m_box->Draw(cellWorld, m_color);

                if (m_showEditOverlay && !ShadowMap::IsInPass()) {
                    // Floor edit uses the same center-marker language as wall edit:
                    // cyan = selectable, gray = currently selected. Draw it on both
                    // sides so editing remains readable from above or below.
                    constexpr float kEditOverlaySurfaceGap = 0.5f;
                    constexpr float kEditBorderThickness = 3.0f;
                    constexpr float kEditMarkerScale = 0.48f;
                    constexpr float kEditBorderHeight = 1.0f;
                    constexpr float kEditInnerHeight = 2.0f;

                    const Color drawColor = m_selectedEditCells[cellIndex] ? m_selectedCellColor : m_editCellColor;
                    const float markerWidth = std::max(1.0f, drawWidth * kEditMarkerScale);
                    const float markerDepth = std::max(1.0f, drawDepth * kEditMarkerScale);
                    const float innerWidth = std::max(1.0f, markerWidth - kEditBorderThickness * 2.0f);
                    const float innerDepth = std::max(1.0f, markerDepth - kEditBorderThickness * 2.0f);

                    const auto drawFloorMarker = [&](float sideSign) {
                        const float surfaceY = sideSign * drawHeight * 0.5f;
                        const float borderCenterY = surfaceY + sideSign * (kEditOverlaySurfaceGap + kEditBorderHeight * 0.5f);
                        const float innerCenterY = surfaceY + sideSign * (kEditOverlaySurfaceGap + kEditInnerHeight * 0.5f);
                        const Matrix4x4 borderWorld =
                            Matrix4x4::CreateTranslation(localX, borderCenterY, localZ) * ownerWorld;
                        const Matrix4x4 innerWorld =
                            Matrix4x4::CreateTranslation(localX, innerCenterY, localZ) * ownerWorld;

                        m_box->SetSize(markerWidth, kEditBorderHeight, markerDepth);
                        m_box->Draw(borderWorld, m_editBorderColor);

                        m_box->SetSize(innerWidth, kEditInnerHeight, innerDepth);
                        m_box->Draw(innerWorld, drawColor);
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
    const float drawWidth = std::max(1.0f, cellWidth - 2.0f);
    const float drawHeight = std::max(1.0f, cellHeight - 2.0f);
    const float drawDepth = std::max(1.0f, m_placement.size.z) + previewPad;

    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int cellIndex = row * 3 + column;
            if (!m_placement.wallCells[cellIndex]) {
                continue;
            }

            const float localX = (static_cast<float>(column) - 1.0f) * cellWidth;
            const float localY = (1.0f - static_cast<float>(row)) * cellHeight;
            const Matrix4x4 cellWorld =
                Matrix4x4::CreateTranslation(localX, localY, 0.0f) * ownerWorld;

            if (m_showEditOverlay && !ShadowMap::IsInPass()) {
                // 編集モード中は、白枠(外側)+水色または選択色(内側、少し手前に
                // 出して白枠と重ならないようにする)の二重描画で、マスごとに
                // 白枠で囲われた見た目にする。
                constexpr float kEditBorderThickness = 6.0f;
                constexpr float kEditInnerDepthBias = 2.0f;

                const Color drawColor = m_selectedEditCells[cellIndex] ? m_selectedCellColor : m_editCellColor;
                const float innerWidth = std::max(1.0f, drawWidth - kEditBorderThickness * 2.0f);
                const float innerHeight = std::max(1.0f, drawHeight - kEditBorderThickness * 2.0f);

                m_box->SetSize(drawWidth, drawHeight, drawDepth);
                m_box->Draw(cellWorld, m_editBorderColor);

                m_box->SetSize(innerWidth, innerHeight, drawDepth + kEditInnerDepthBias);
                m_box->Draw(cellWorld, drawColor);
            }
            else {
                m_box->SetSize(drawWidth, drawHeight, drawDepth);
                m_box->Draw(cellWorld, m_color);
            }
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void BuildingPieceComponent::OnShutdown()
{
    m_box.reset();
}
