// -----------------------------
//  StageEditorController を複数の .cpp に分けたときに共通で使う、
//  インクルードとファイル内定数・補助関数。
//  ここは scene/StageEditor*.cpp からだけ読み込む。他から使わない。
//  分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------
#pragma once

#include "scene/StageEditor/StageEditorController.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_set>

#include <DirectXMath.h>

#include "Application.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"
#include "scene/GameScene/GameScene.h"
#include "scene/LoadingScene.h"
#include "scene/StageSelection.h"
#include "system/BuildConfig.h"
#include "system/Scene/SceneManager.h"
#include "system/C3DShape.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/DebugUI.h"
#include "system/renderer.h"
#include "system/SkyRenderer.h"
#include "system/utility.h"
#include "system/imgui/imgui.h"

// -----------------------------
//  StageEditor の実装ファイルだけで使う定数・補助関数。
// -----------------------------
namespace StageEditorInternal
{
// MSVC は既定で narrow 文字列リテラルを実行文字セット(このPCでは CP932)へ変換するため、
// 日本語をそのまま ImGui(UTF-8 想定)へ渡すと文字化けする。u8"" リテラルで UTF-8 バイト列を
// 保証し、それを const char* として ImGui へ渡すためのヘルパ。
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

// 画像の下に確保する高さ。フッター(操作早見表 / 状態表示)はツールバーと「?」へ移したので 0。
constexpr float kSceneViewReservedHeight = 0.0f;
constexpr float kGameViewReservedHeight = 0.0f;
constexpr float kToolbarHeight = 84.0f;   // 2 段レイアウト(操作行 / ギズモ・スナップ行)
constexpr float kDebugInfoHeight = 56.0f;
constexpr float kSplitterThickness = 6.0f;

// エディタの各パネル共通フラグ。位置/サイズは ComputeLayout が毎フレーム決めるので
// ユーザーによる移動/リサイズ/畳み込み/ini 保存を禁止し、フォーカスで前面へ来ないようにする。
constexpr ImGuiWindowFlags kPanelFlags =
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
    | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
// near を 1 → 5 に上げて深度バッファの精度を稼ぐ(遠くの面同士の Z-fight 低減)。
// SceneView オービットは最短でも 10 まで、GameView パネルの TPS カメラも壁からは
// コリジョンマージン分離れるため、5 で手前がクリップされることは実質ない。
constexpr float kNearPlane = 5.0f;
constexpr float kFarPlane = 60000.0f;
constexpr float kCameraDistanceMin = 10.0f;      // これ以上寄れない下限(コリジョンではなく単純クランプ)
constexpr float kCameraDistanceMax = 30000.0f;
constexpr float kPositionEpsilon = 0.5f;
constexpr float kHandlePickPixels = 12.0f;
constexpr float kSceneFovYRadians = 0.733038f;   // 42 度
constexpr float kGizmoScreenPixels = 90.0f;       // ギズモ軸長(画面ピクセル一定)
constexpr float kScreenHandlePixels = 7.0f;        // スクリーン移動ハンドルの半径

// 凸四角形(画面座標)内に点があるか。
inline bool PointInQuad(const ImVec2& p, const ImVec2 q[4])
{
    float sign = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const ImVec2& a = q[i];
        const ImVec2& b = q[(i + 1) % 4];
        const float cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        if (std::abs(cross) < 1e-4f) {
            continue;
        }
        const float s = (cross > 0.0f) ? 1.0f : -1.0f;
        if (sign == 0.0f) {
            sign = s;
        }
        else if (s != sign) {
            return false;
        }
    }
    return true;
}

inline const char* StageDisplayName(StageId stageId)
{
    switch (stageId) {
    case StageId::FreeBuild: return "FreeBuild";
    case StageId::Prototype: return "Prototype";
    case StageId::Stage1:    return "Stage1";
    case StageId::Tutorial:
    default:                 return "Tutorial";
    }
}

inline const char* TypeName(BuildingType type)
{
    switch (type) {
    case BuildingType::Wall:   return "Wall";
    case BuildingType::Floor:  return "Floor";
    case BuildingType::Stairs: return "Stairs";
    default:                   return "Piece";
    }
}

inline bool EnvFlagEnabled(const char* name)
{
    char* value = nullptr;
    std::size_t length = 0;
    const errno_t err = _dupenv_s(&value, &length, name);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}

inline std::string EnvValue(const char* name)
{
    char* value = nullptr;
    std::size_t length = 0;
    std::string result;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        result = value;
    }
    std::free(value);
    return result;
}

// 壁は yaw で footprint の X/Z が入れ替わる。軸平行の外接半径を返す。
inline void PieceHalfExtent(const BuildingPiecePlacement& placement, float& halfX, float& halfY, float& halfZ)
{
    const bool rotateRightAngle = (std::abs(placement.yawQuarterTurns) % 2) != 0;
    halfX = (rotateRightAngle ? placement.size.z : placement.size.x) * 0.5f;
    halfY = placement.size.y * 0.5f;
    halfZ = (rotateRightAngle ? placement.size.x : placement.size.z) * 0.5f;

    // 階段は 45 度傾けた箱として描画され、実際には 1 グリッドセル(gridSize 立方)を
    // 占める。判定用の外接箱も見た目に合わせて高さをセル 1 段ぶんにする(平たいスラブの
    // ままだと選択枠・端吸着・隙間判定・浮きチェックが見た目とずれる)。
    if (placement.type == BuildingType::Stairs) {
        halfY = std::max({ halfX, halfZ, placement.gridSize * 0.5f });
    }
}

// ローカル軸(yaw 回転後)をワールドベクトルで返す。
inline Vector3 LocalAxisWorld(int axis, int yawQuarterTurns)
{
    const int y = ((yawQuarterTurns % 4) + 4) % 4;
    if (axis == 1) {
        return Vector3(0.0f, 1.0f, 0.0f);
    }
    // axis 0 = local X, axis 2 = local Z
    Vector3 base = (axis == 0) ? Vector3(1.0f, 0.0f, 0.0f) : Vector3(0.0f, 0.0f, 1.0f);
    switch (y) {
    case 1: return Vector3(-base.z, 0.0f, base.x);
    case 2: return Vector3(-base.x, 0.0f, -base.z);
    case 3: return Vector3(base.z, 0.0f, -base.x);
    default: return base;
    }
}

inline float PointSegmentDistance(const ImVec2& p, const ImVec2& a, const ImVec2& b)
{
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float lenSq = abx * abx + aby * aby;
    float t = 0.0f;
    if (lenSq > 1e-6f) {
        t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const float cx = a.x + abx * t;
    const float cy = a.y + aby * t;
    const float dx = p.x - cx;
    const float dy = p.y - cy;
    return std::sqrt(dx * dx + dy * dy);
}

}
