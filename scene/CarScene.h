#pragma once
#include <memory>
#include <array>
#include <cstdint>
#include <string>
#include "../system/commontypes.h"
#include "../system/Scene/SceneClassFactory.h"
#include "../system/Scene/SceneBase.h"
#include "../system/C3DShape.h"
#include "../system/Camera.h"
#include "../system/CStaticMesh.h"
#include "../system/CStaticMeshRenderer.h"
#include "../system/BuildConfig.h"

#if GAME_ENABLE_DEBUG_UI
#include "../system/DebugUI.h"
#include <vector>
#endif


class CarScene : public SceneBase 
{
	// 回転角度
	Vector3 m_Rotation{};

	// 現在の姿勢を表すクォータニオン
	Quaternion m_RotationQ{};

	// 現在の姿勢を表す行列
	Matrix4x4 m_RotationMtx{};

	Matrix4x4 m_ScaleMtx{};
public:
	explicit CarScene();
	void debugRubikCubeRotation();
	void debugRubikCubeLocalRotation();

	void debugModelSelect();

protected:
	// SceneBaseの初期化入口。CarScene用リソースとCameraManager登録を行う。
	void OnInit() override;

	// SceneBaseの更新入口。DebugFreeCamera切り替えと既存デバッグ更新を行う。
	void OnUpdate(uint64_t deltatime) override;

	// SceneBaseの描画入口。Active Cameraを反映して既存モデルを描画する。
	void OnDraw(uint64_t deltatime) override;

	// SceneBaseの終了入口。登録したDebugUIとCameraManagerの参照を解除する。
	void OnDispose() override;

private:
	Camera m_camera;									// 固定カメラ

#if GAME_ENABLE_DEBUG_UI
	// CarSceneが登録したDebugUIコールバックID。
	// dispose時に解除し、破棄済みthisが呼ばれないようにする。
	std::vector<DebugUI::DebugCallbackId> m_debugCallbackIds;
#endif

	std::unique_ptr<Box> m_shapecube;					// 立方体
	std::array<std::unique_ptr<Segment>,3> m_segments;	// ローカル軸表示用線分

	// 今表示しているメッシュのID
	std::string m_meshid{};

	// BBOX表示モード
	// 0 = AABB
	// 1 = OBB
	int m_BBoxMode = 1;

	// Boxにも使うスケール値
	Vector3 m_BoxScale{ 1.0f, 1.0f, 1.0f };

	// AABB表示用モデルの位置
	Vector3 m_Position{ 0.0f, 0.0f, 0.0f };

	// AABB表示用の前回ローカル回転入力
	Vector3 m_PrevRotation{ 0.0f, 0.0f, 0.0f };

	// ========================================
	// 複数OBB表示用
	// ========================================
	static constexpr int DEBUG_OBB_NUM = 3;

	std::array<Vector3, DEBUG_OBB_NUM> m_DebugOBBPos{};
	std::array<Vector3, DEBUG_OBB_NUM> m_DebugOBBRot{};
	std::array<Vector3, DEBUG_OBB_NUM> m_DebugOBBScale{};
	std::array<Color, DEBUG_OBB_NUM> m_DebugOBBColor{};

	// 各OBBの前回ローカル回転入力
	std::array<Vector3, DEBUG_OBB_NUM> m_DebugOBBPrevRot{};

	// 各OBBの姿勢クオータニオン
	std::array<Quaternion, DEBUG_OBB_NUM> m_DebugOBBQ{};

	// 現在編集しているOBB番号
	int m_SelectedDebugOBBIndex = 0;

	// 複数OBB表示用モデルID
	std::array<std::string, DEBUG_OBB_NUM> m_DebugOBBMeshID{};

	// ========================================
	// OBB同士の当たり判定用
	// ========================================
	bool m_OBBHit = false;

	// OBBダメージ点滅用
	std::array<float, DEBUG_OBB_NUM> m_DebugOBBDamageTimer{};

	// 点滅の継続時間
	float m_OBBDamageFlashTime = 0.5f;
};

REGISTER_CLASS(CarScene)





