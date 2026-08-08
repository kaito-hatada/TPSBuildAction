#include    <memory>
#include	<string>
#include	<array>
#include	<vector>
#include	<cstdint>
#include	<fstream>
#include	"CarScene.h"
#include	"../system/CShader.h"
#include	"../system/MeshManager.h"
#include	"../system/CStaticMesh.h"
#include	"../system/CStaticMeshRenderer.h"
#include	"../system/renderer.h"
#include	"../system/meshmanager.h"
#include	"../system/CameraManager.h"
#include	"../system/CDirectInput.h"
#include	<filesystem>
#include	<string_view>
#include	"../system/collision.h"
#include	<algorithm>
#include    <cmath>

#include "../system/BuildConfig.h"

#if GAME_ENABLE_DEBUG_CAMERA
#include "../system/DebugFreeCamera.h"
#endif

// ImGui本体用。Releaseでも使う
#if GAME_ENABLE_IMGUI
#include "../system/imgui/imgui.h"
#endif

// DebugUI用。Releaseでは使わない
#if GAME_ENABLE_DEBUG_UI
#include "../system/DebugUI.h"
#endif

namespace {

	struct Load3DInfo {
		std::string filename;
		std::string texdirectoryname;
		Load3DInfo(std::string p1, std::string p2) {
			filename = p1;
			texdirectoryname = p2;
		}
	};

	std::string getfilename(std::string_view filestring) {
		auto u8name = std::filesystem::path(filestring).filename().u8string();
		return { reinterpret_cast<const char*>(u8name.data()), u8name.size() };
	}

	std::array<Load3DInfo, 15> g_loadmodel =
	{
			Load3DInfo(
				"assets/model/car000.x",			// モデル名
				"assets/model/"),					// テクスチャのパス

			Load3DInfo(
				"assets/model/car001.x",			// モデル名
				"assets/model/"),					// テクスチャのパス

			Load3DInfo(
				"assets/model/car002.x",			// モデル名
				"assets/model/"),					// テクスチャのパス

			Load3DInfo(
				"assets/model/f1.x",				// モデル名
				"assets/model/"),					// テクスチャのパス

			Load3DInfo(
				"assets/model/akai/akai.fbx",		// モデル名
				"assets/model/akai/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/Blue/Blue.pmx",		// モデル名
				"assets/model/Blue/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/glinco/glinco.pmx",	// モデル名
				"assets/model/glinco/"),			// テクスチャのパス

			Load3DInfo(
				"assets/model/hal/hal.pmx",			// モデル名
				"assets/model/hal/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/man/man.fbx",			// モデル名
				"assets/model/man/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/obj/goal.obj",		// モデル名
				"assets/model/obj/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/obj/cylinder.obj",	// モデル名
				"assets/model/obj/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/starwars/TIE_Fighter.x",				// モデル名
				"assets/model/starwars/texture/TIE-Fighter"),		// テクスチャのパス

			Load3DInfo(
				"assets/model/woman/woman.fbx",		// モデル名
				"assets/model/woman/"),				// テクスチャのパス

			Load3DInfo(
				"assets/model/jack1/JACK式ポプ子1.1.pmx",	// モデル名
				"assets/model/jack1/"),						// テクスチャのパス

			Load3DInfo(
				"assets/model/testModel/Meshy_AI_Silver_Sentinel_0609045726_texture.fbx",	// モデル名
				"assets/model/testModel/")						// テクスチャのパス
	};

	// for debug
	void debugMeshinfo(std::string meshID) {

		CStaticMesh* smesh = MeshManager::getMesh<CStaticMesh>(meshID);
		const std::vector<VERTEX_3D>& vertices = smesh->GetVertices();
		const std::vector<uint32_t>& indices = smesh->GetIndices();
		const std::vector<SUBSET>& subsets = smesh->GetSubsets();

		{
			// テキストファイルとして開く
			std::ofstream ofs("vertices.txt");

			// 小数点以下6桁で出力
			ofs << std::fixed << std::setprecision(6);

			// ヘッダー
			ofs << "Index X Y Z\n";

			for (size_t i = 0; i < vertices.size(); ++i)
			{
				const Vector3& pos = vertices[i].Position;

				ofs << i << " "
					<< pos.x << " "
					<< pos.y << " "
					<< pos.z << "\n";
			}
		}

		{
			// テキストファイルとして開く
			std::ofstream ofs("indices.txt");

			// 小数点以下6桁で出力
			ofs << std::fixed << std::setprecision(6);

			// ヘッダー
			ofs << "Index \n";

			for (size_t i = 0; i < indices.size(); ++i)
			{
				const uint32_t& index = indices[i];

				ofs << i << " "
					<< index << "\n";
			}
		}

		// subsetの情報を出力
		{
			// テキストファイルとして開く
			std::ofstream ofs("subsets.txt");

			// 小数点以下6桁で出力
			ofs << std::fixed << std::setprecision(6);

			// ヘッダー
			ofs << "subset \n";

			for (size_t i = 0; i < subsets.size(); ++i)
			{
				const SUBSET& subset = subsets[i];

				ofs << i << " "
					<< subset.MaterialIdx << " "
					<< subset.IndexBase << "/"
					<< subset.IndexNum << ":"
					<< subset.VertexBase << "/"
					<< subset.VertexNum << ":"
					<< "\n";
			}
		}
	}

	// 選択モデルの頂点からAABBを計算する
	GM31::GE::Collision::BoundingBoxAABB CalcAABBFromVertices(
		const std::vector<VERTEX_3D>& vertices)
	{
		GM31::GE::Collision::BoundingBoxAABB aabb{};

		if (vertices.empty())
		{
			return aabb;
		}

		Vector3 minPos = vertices[0].Position;
		Vector3 maxPos = vertices[0].Position;

		for (const auto& vertex : vertices)
		{
			const Vector3& pos = vertex.Position;

			minPos.x = std::min(minPos.x, pos.x);
			minPos.y = std::min(minPos.y, pos.y);
			minPos.z = std::min(minPos.z, pos.z);

			maxPos.x = std::max(maxPos.x, pos.x);
			maxPos.y = std::max(maxPos.y, pos.y);
			maxPos.z = std::max(maxPos.z, pos.z);
		}

		aabb.min = minPos;
		aabb.max = maxPos;

		return aabb;
	}

	// ========================================
	// 指定モデルをMeshManagerに登録する
	// すでに登録済みなら何もしない
	// ========================================
	void LoadModelIfNeeded(int modelIndex, std::string& outMeshID)
	{
		if (modelIndex < 0 || modelIndex >= g_loadmodel.size())
		{
			return;
		}

		outMeshID = getfilename(g_loadmodel[modelIndex].filename);

		if (MeshManager::ContainsRenderer(outMeshID) == true)
		{
			return;
		}

		// メッシュを生成
		std::unique_ptr<CStaticMesh> mesh = std::make_unique<CStaticMesh>();
		mesh->Load(
			g_loadmodel[modelIndex].filename,
			g_loadmodel[modelIndex].texdirectoryname
		);

		// メッシュレンダラを生成
		std::unique_ptr<CStaticMeshRenderer> meshrenderer =
			std::make_unique<CStaticMeshRenderer>();

		meshrenderer->Init(*mesh.get());

		MeshManager::RegisterMesh<CStaticMesh>(outMeshID, std::move(mesh));
		MeshManager::RegisterMeshRenderer<CStaticMeshRenderer>(outMeshID, std::move(meshrenderer));
	}
}

// AABBの8頂点を取得する
std::array<Vector3, 8> GetAABBCorners(
	const GM31::GE::Collision::BoundingBoxAABB& aabb)
{
	return
	{
		Vector3(aabb.min.x, aabb.min.y, aabb.min.z),
		Vector3(aabb.max.x, aabb.min.y, aabb.min.z),
		Vector3(aabb.min.x, aabb.max.y, aabb.min.z),
		Vector3(aabb.max.x, aabb.max.y, aabb.min.z),

		Vector3(aabb.min.x, aabb.min.y, aabb.max.z),
		Vector3(aabb.max.x, aabb.min.y, aabb.max.z),
		Vector3(aabb.min.x, aabb.max.y, aabb.max.z),
		Vector3(aabb.max.x, aabb.max.y, aabb.max.z),
	};
}


// AABBを行列で変換した後、もう一度AABBを作り直す
GM31::GE::Collision::BoundingBoxAABB TransformAABBByMatrix(
	const GM31::GE::Collision::BoundingBoxAABB& localAABB,
	const Matrix4x4& worldMtx)
{
	// AABBの8頂点を取得
	std::array<Vector3, 8> corners = GetAABBCorners(localAABB);

	// 1個目の頂点を変換して初期値にする
	Vector3 transformed = Vector3::Transform(corners[0], worldMtx);

	Vector3 minPos = transformed;
	Vector3 maxPos = transformed;

	// 残りの頂点も変換してmin/maxを取り直す
	for (int i = 1; i < corners.size(); i++)
	{
		transformed = Vector3::Transform(corners[i], worldMtx);

		minPos.x = std::min(minPos.x, transformed.x);
		minPos.y = std::min(minPos.y, transformed.y);
		minPos.z = std::min(minPos.z, transformed.z);

		maxPos.x = std::max(maxPos.x, transformed.x);
		maxPos.y = std::max(maxPos.y, transformed.y);
		maxPos.z = std::max(maxPos.z, transformed.z);
	}

	// min/maxから中心とサイズを求める
	Vector3 size = maxPos - minPos;
	Vector3 center = (minPos + maxPos) / 2.0f;

	// 資料のSetAABBを使ってAABBを作る
	return GM31::GE::Collision::SetAABB(
		center,
		size.x,
		size.y,
		size.z
	);
}

// ========================================
// XYZ回転行列を作成
// ========================================
Matrix4x4 CreateRotationMatrix(const Vector3& rot)
{
	Matrix4x4 rotX = Matrix4x4::CreateRotationX(rot.x);
	Matrix4x4 rotY = Matrix4x4::CreateRotationY(rot.y);
	Matrix4x4 rotZ = Matrix4x4::CreateRotationZ(rot.z);

	return rotX * rotY * rotZ;
}

// ========================================
// SRT行列を作成
// scale → rotate → translate
// ========================================
Matrix4x4 CreateSRTMatrix(
	const Vector3& pos,
	const Vector3& rot,
	const Vector3& scale)
{
	Matrix4x4 scaleMtx = Matrix4x4::CreateScale(scale);
	Matrix4x4 rotMtx = CreateRotationMatrix(rot);
	Matrix4x4 transMtx = Matrix4x4::CreateTranslation(pos);

	return scaleMtx * rotMtx * transMtx;
}

// ========================================
// クオータニオンからSRT行列を作成
// scale → quaternion rotation → translate
// ========================================
Matrix4x4 CreateSQTMatrix(
	const Vector3& pos,
	const Quaternion& q,
	const Vector3& scale)
{
	Matrix4x4 scaleMtx = Matrix4x4::CreateScale(scale);
	Matrix4x4 rotMtx = Matrix4x4::CreateFromQuaternion(q);
	Matrix4x4 transMtx = Matrix4x4::CreateTranslation(pos);

	return scaleMtx * rotMtx * transMtx;
}

// ========================================
// OBB判定用データ
// ========================================
struct DebugOBBData
{
	Vector3 center{ 0.0f, 0.0f, 0.0f };

	std::array<Vector3, 3> axis =
	{
		Vector3(1.0f, 0.0f, 0.0f),
		Vector3(0.0f, 1.0f, 0.0f),
		Vector3(0.0f, 0.0f, 1.0f)
	};

	Vector3 halfSize{ 0.0f, 0.0f, 0.0f };

	Vector3 localCenter{ 0.0f, 0.0f, 0.0f };
	Vector3 localSize{ 0.0f, 0.0f, 0.0f };

	Matrix4x4 worldMtx = Matrix4x4::Identity;

	bool valid = false;
};

// ========================================
// Dot積
// ========================================
float DotVector(const Vector3& a, const Vector3& b)
{
	return a.x * b.x + a.y * b.y + a.z * b.z;
}

// ========================================
// Cross積
// ========================================
Vector3 CrossVector(const Vector3& a, const Vector3& b)
{
	return Vector3(
		a.y * b.z - a.z * b.y,
		a.z * b.x - a.x * b.z,
		a.x * b.y - a.y * b.x
	);
}

// ========================================
// 長さの2乗
// ========================================
float LengthSqVector(const Vector3& v)
{
	return DotVector(v, v);
}

// ========================================
// 正規化
// ========================================
Vector3 NormalizeVector(const Vector3& v)
{
	float lenSq = LengthSqVector(v);

	if (lenSq <= 0.000001f)
	{
		return Vector3(0.0f, 0.0f, 0.0f);
	}

	float len = std::sqrt(lenSq);

	return Vector3(
		v.x / len,
		v.y / len,
		v.z / len
	);
}

// ========================================
// 車モデルから判定用OBBを作成
// ========================================
DebugOBBData CreateDebugOBBData(
	const std::string& meshID,
	const Vector3& pos,
	const Quaternion& rotQ,
	const Vector3& scale)
{
	DebugOBBData obb{};

	if (meshID.empty())
	{
		return obb;
	}

	if (MeshManager::ContainsRenderer(meshID) == false)
	{
		return obb;
	}

	CStaticMesh* mesh = MeshManager::getMesh<CStaticMesh>(meshID);

	if (mesh == nullptr)
	{
		return obb;
	}

	const std::vector<VERTEX_3D>& vertices = mesh->GetVertices();

	if (vertices.empty())
	{
		return obb;
	}

	// ----------------------------------------
	// モデルのローカルAABBを作る
	// ----------------------------------------
	GM31::GE::Collision::BoundingBoxAABB localAABB =
		CalcAABBFromVertices(vertices);

	Vector3 localSize = localAABB.max - localAABB.min;
	Vector3 localCenter = (localAABB.min + localAABB.max) / 2.0f;

	// ----------------------------------------
	// 車のワールド行列
	// ----------------------------------------
	Matrix4x4 worldMtx = CreateSQTMatrix(pos, rotQ, scale);

	// ----------------------------------------
	// OBBの中心をワールド座標に変換
	// ----------------------------------------
	Vector3 worldCenter = Vector3::Transform(localCenter, worldMtx);

	// ----------------------------------------
	// QuaternionからOBBのローカル軸を取得
	// ----------------------------------------
	Matrix4x4 rotMtx = Matrix4x4::CreateFromQuaternion(rotQ);

	obb.axis[0] = NormalizeVector(rotMtx.Right());
	obb.axis[1] = NormalizeVector(rotMtx.Up());
	obb.axis[2] = NormalizeVector(rotMtx.Forward());

	// ----------------------------------------
	// halfSizeにはscaleを反映する
	// ----------------------------------------
	obb.halfSize = Vector3(
		std::fabs(localSize.x * scale.x) * 0.5f,
		std::fabs(localSize.y * scale.y) * 0.5f,
		std::fabs(localSize.z * scale.z) * 0.5f
	);

	obb.center = worldCenter;
	obb.localCenter = localCenter;
	obb.localSize = localSize;
	obb.worldMtx = worldMtx;
	obb.valid = true;

	return obb;
}

// ========================================
// DebugOBBData を Collision.cpp用の BoundingBoxOBB に変換
// ========================================
GM31::GE::Collision::BoundingBoxOBB ConvertToCollisionOBB(
	const DebugOBBData& debugOBB)
{
	GM31::GE::Collision::BoundingBoxOBB obb{};

	obb.worldcenter = debugOBB.center;
	obb.center = Vector3(0.0f, 0.0f, 0.0f);

	obb.axisX = debugOBB.axis[0];
	obb.axisY = debugOBB.axis[1];
	obb.axisZ = debugOBB.axis[2];

	obb.lengthx = debugOBB.halfSize.x * 2.0f;
	obb.lengthy = debugOBB.halfSize.y * 2.0f;
	obb.lengthz = debugOBB.halfSize.z * 2.0f;

	obb.min = debugOBB.center - debugOBB.halfSize;
	obb.max = debugOBB.center + debugOBB.halfSize;

	return obb;
}

// ========================================
// 1本の軸で分離しているか調べる
// trueなら「この軸では離れている」
// ========================================
bool IsSeparatedOnAxis(
	const DebugOBBData& a,
	const DebugOBBData& b,
	const Vector3& axis)
{
	// 外積軸が0に近い場合は判定しない
	if (LengthSqVector(axis) <= 0.000001f)
	{
		return false;
	}

	Vector3 n = NormalizeVector(axis);

	Vector3 centerDiff = b.center - a.center;

	float distance = std::fabs(DotVector(centerDiff, n));

	float radiusA =
		a.halfSize.x * std::fabs(DotVector(a.axis[0], n)) +
		a.halfSize.y * std::fabs(DotVector(a.axis[1], n)) +
		a.halfSize.z * std::fabs(DotVector(a.axis[2], n));

	float radiusB =
		b.halfSize.x * std::fabs(DotVector(b.axis[0], n)) +
		b.halfSize.y * std::fabs(DotVector(b.axis[1], n)) +
		b.halfSize.z * std::fabs(DotVector(b.axis[2], n));

	return distance > radiusA + radiusB;
}

// ========================================
// OBB同士の当たり判定
// 分離軸判定
// ========================================
bool CollisionDebugOBB(
	const DebugOBBData& a,
	const DebugOBBData& b)
{
	if (a.valid == false || b.valid == false)
	{
		return false;
	}

	// ----------------------------------------
	// Aのローカル軸3本
	// ----------------------------------------
	for (int i = 0; i < 3; i++)
	{
		if (IsSeparatedOnAxis(a, b, a.axis[i]))
		{
			return false;
		}
	}

	// ----------------------------------------
	// Bのローカル軸3本
	// ----------------------------------------
	for (int i = 0; i < 3; i++)
	{
		if (IsSeparatedOnAxis(a, b, b.axis[i]))
		{
			return false;
		}
	}

	// ----------------------------------------
	// A軸 × B軸 の外積9本
	// ----------------------------------------
	for (int aAxis = 0; aAxis < 3; aAxis++)
	{
		for (int bAxis = 0; bAxis < 3; bAxis++)
		{
			Vector3 crossAxis = CrossVector(
				a.axis[aAxis],
				b.axis[bAxis]
			);

			if (IsSeparatedOnAxis(a, b, crossAxis))
			{
				return false;
			}
		}
	}

	// 15軸すべてで分離していなければ当たっている
	return true;
}

// ========================================
// 赤 → 白を繰り返す点滅カラーを作成
// ========================================
Color CreateDamageFlashColor()
{
	// 0.0 ～ 1.0 を行き来する値
	float flash =
		(std::sin(static_cast<float>(ImGui::GetTime()) * 30.0f) + 1.0f) * 0.5f;

	// flash = 0.0 の時は赤
	// flash = 1.0 の時は白
	return Color(
		1.0f,
		flash,
		flash,
		0.65f
	);
}

// ========================================
// Rotation入力値ぶん、毎フレームローカル軸回転させる
// ========================================
void ApplyLocalRotationPerFrame(
	Quaternion& rotationQ,
	const Vector3& rotationInput)
{
	// 何も入力されていないなら回転しない
	if (rotationInput.x == 0.0f &&
		rotationInput.y == 0.0f &&
		rotationInput.z == 0.0f)
	{
		return;
	}

	// 現在のクオータニオンから回転行列を作る
	Matrix4x4 currentRotMtx = Matrix4x4::CreateFromQuaternion(rotationQ);

	// 現在のローカル軸を取得
	Vector3 right = currentRotMtx.Right();		// ローカルX軸
	Vector3 up = currentRotMtx.Up();				// ローカルY軸
	Vector3 forward = currentRotMtx.Forward();	// ローカルZ軸

	// 入力値ぶん、毎フレーム回転させる
	Quaternion qx = Quaternion::CreateFromAxisAngle(right, rotationInput.x);
	Quaternion qy = Quaternion::CreateFromAxisAngle(up, rotationInput.y);
	Quaternion qz = Quaternion::CreateFromAxisAngle(forward, rotationInput.z);

	// 現在の姿勢にローカル軸回転を追加
	rotationQ = rotationQ * qx * qy * qz;
}

// ========================================
// ImGuiの回転スライダー値の差分だけ
// 現在のローカル軸に対してクオータニオン回転を追加する
// ========================================
void ApplyLocalRotationByQuaternion(
	Quaternion& rotationQ,
	Vector3& currentInputAngle,
	Vector3& prevInputAngle)
{
	// 前回から増えた角度だけを求める
	Vector3 deltaAngle = currentInputAngle - prevInputAngle;

	// 変化がないなら何もしない
	if (deltaAngle.x == 0.0f &&
		deltaAngle.y == 0.0f &&
		deltaAngle.z == 0.0f)
	{
		return;
	}

	// 現在のクオータニオンから姿勢行列を作る
	Matrix4x4 currentRotMtx = Matrix4x4::CreateFromQuaternion(rotationQ);

	// 現在のローカル軸を取得
	Vector3 right = currentRotMtx.Right();		// ローカルX軸
	Vector3 up = currentRotMtx.Up();				// ローカルY軸
	Vector3 forward = currentRotMtx.Forward();	// ローカルZ軸

	// 差分角度だけローカル軸回転を作る
	Quaternion qx = Quaternion::CreateFromAxisAngle(right, deltaAngle.x);
	Quaternion qy = Quaternion::CreateFromAxisAngle(up, deltaAngle.y);
	Quaternion qz = Quaternion::CreateFromAxisAngle(forward, deltaAngle.z);

	// 現在の姿勢に差分回転を追加
	rotationQ = rotationQ * qx * qy * qz;

	// 今回の入力値を保存
	prevInputAngle = currentInputAngle;
}

// モデル選択
#if GAME_ENABLE_DEBUG_UI
void CarScene::debugModelSelect()
{
	static int selected_model = 0;

	ImGui::Begin("Model Selector");

	// 現在選択されているモデルの名前をプレビュー用に取得（範囲外アクセスも防止）
	std::string preview_name = "None";
	if (selected_model >= 0 && selected_model < g_loadmodel.size())
	{
		preview_name = getfilename(g_loadmodel[selected_model].filename);
	}

	// BeginComboを使ってドロップダウンを作成
	if (ImGui::BeginCombo("Model", preview_name.c_str()))
	{
		for (int i = 0; i < g_loadmodel.size(); ++i)
		{
			const bool is_selected = (selected_model == i);
			std::string item_name = getfilename(g_loadmodel[i].filename);

			// リストの各アイテムを描画し、クリックされたか判定
			if (ImGui::Selectable(item_name.c_str(), is_selected))
			{
				selected_model = i;

				m_meshid = getfilename(g_loadmodel[selected_model].filename);

				if (MeshManager::ContainsRenderer(item_name) == false) {

					// メッシュを生成
					std::unique_ptr<CStaticMesh> mesh = std::make_unique<CStaticMesh>();
					mesh->Load(g_loadmodel[selected_model].filename, g_loadmodel[selected_model].texdirectoryname);

					// メッシュレンダラを生成
					std::unique_ptr<CStaticMeshRenderer> meshrenderer = std::make_unique<CStaticMeshRenderer>();
					meshrenderer->Init(*mesh.get());

					MeshManager::RegisterMesh<CStaticMesh>(m_meshid, std::move(mesh));
					MeshManager::RegisterMeshRenderer<CStaticMeshRenderer>(m_meshid, std::move(meshrenderer));

				}

			}

			// ドロップダウンを開いた時、現在選択されているアイテムにフォーカスを合わせる
			if (is_selected)
			{
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}

	ImGui::Text("Selected Model: %d", selected_model);

	ImGui::End();
}
#endif

// 角度から姿勢行列をつくる
#if GAME_ENABLE_DEBUG_UI
void CarScene::debugRubikCubeRotation()
{

	ImGui::Begin("DebugRubikCube Rotation");

	ImGui::SliderFloat("X Rotation", &m_Rotation.x, 0.0f, PI);
	ImGui::SliderFloat("Y Rotation", &m_Rotation.y, 0.0f, PI);
	ImGui::SliderFloat("Z Rotation", &m_Rotation.z, 0.0f, PI);

	// 回転角度から回転行列を作成
	Matrix4x4 rotmtxX = Matrix4x4::CreateRotationX(m_Rotation.x);
	Matrix4x4 rotmtxY = Matrix4x4::CreateRotationY(m_Rotation.y);
	Matrix4x4 rotmtxZ = Matrix4x4::CreateRotationZ(m_Rotation.z);

	// 合成
	m_RotationMtx = rotmtxX * rotmtxY * rotmtxZ;

	// カメラの位置を極座標からデカルト座標に変換
	ImGui::End();
}
#endif

// ローカル軸回転
#if GAME_ENABLE_DEBUG_UI
void CarScene::debugRubikCubeLocalRotation()
{
	ImGui::Begin("DebugRubikCube Local Rotation");

	// ========================================
	// BBOX表示モード切り替え
	// ========================================
	ImGui::Text("Bounding Box Mode");

	ImGui::RadioButton("AABB", &m_BBoxMode, 0);
	ImGui::SameLine();
	ImGui::RadioButton("OBB", &m_BBoxMode, 1);

	ImGui::Separator();

	// ========================================
	// AABB Mode
	// 選択モデルをクオータニオンでローカル軸回転
	// ========================================
	if (m_BBoxMode == 0)
	{
		ImGui::Text("AABB Model Transform");

		ImGui::SliderFloat3(
			"Position",
			&m_Position.x,
			-300.0f,
			300.0f
		);

		ImGui::SliderFloat3(
			"Local Rotation",
			&m_Rotation.x,
			-0.05f,
			0.05f
		);

		// スライダーを触っている間だけ毎フレーム回転
		if (ImGui::IsItemActive())
		{
			ApplyLocalRotationPerFrame(
				m_RotationQ,
				m_Rotation
			);
		}

		// スライダーから手を離したらRotation入力値を0に戻す
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			m_Rotation = Vector3(0.0f, 0.0f, 0.0f);
		}

		ImGui::SliderFloat3(
			"Scale",
			&m_BoxScale.x,
			0.1f,
			20.0f
		);

		// スライダーの差分だけローカル軸回転を追加
		ApplyLocalRotationByQuaternion(
			m_RotationQ,
			m_Rotation,
			m_PrevRotation
		);

		// 描画・AABB用の行列も更新
		m_RotationMtx = Matrix4x4::CreateFromQuaternion(m_RotationQ);
		m_ScaleMtx = Matrix4x4::CreateScale(m_BoxScale);

		if (ImGui::Button("Reset AABB Rotation"))
		{
			m_Rotation = Vector3(0.0f, 0.0f, 0.0f);
			m_PrevRotation = Vector3(0.0f, 0.0f, 0.0f);
			m_RotationQ = Quaternion::Identity;
			m_RotationMtx = Matrix4x4::Identity;
		}
	}
	// ========================================
	// OBB Mode
	// 赤い車 car000 / 黄色い車 car001 を操作する
	// ========================================
	else
	{
		ImGui::Text("OBB Car Transform");

		const char* obbNames[2] =
		{
			"OBB 0 : Red car000",
			"OBB 1 : Yellow car001"
		};

		ImGui::Combo(
			"Edit Car",
			&m_SelectedDebugOBBIndex,
			obbNames,
			2
		);

		int index = m_SelectedDebugOBBIndex;

		ImGui::SliderFloat3(
			"Position",
			&m_DebugOBBPos[index].x,
			-300.0f,
			300.0f
		);

		ImGui::SliderFloat3(
			"Local Rotation",
			&m_DebugOBBRot[index].x,
			-0.05f,
			0.05f
		);

		// スライダーを触っている間だけローカル軸回転を加算
		if (ImGui::IsItemActive())
		{
			ApplyLocalRotationPerFrame(
				m_DebugOBBQ[index],
				m_DebugOBBRot[index]
			);
		}

		// スライダーから手を離したら入力値を0に戻す
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			m_DebugOBBRot[index] = Vector3(0.0f, 0.0f, 0.0f);
		}

		ImGui::SliderFloat3(
			"Scale",
			&m_DebugOBBScale[index].x,
			0.1f,
			5.0f
		);

		if (ImGui::Button("Reset Selected OBB Rotation"))
		{
			m_DebugOBBRot[index] = Vector3(0.0f, 0.0f, 0.0f);
			m_DebugOBBQ[index] = Quaternion::Identity;
		}

		ImGui::Separator();

		if (m_OBBHit)
		{
			ImGui::Text("OBB Collision : HIT");
		}
		else
		{
			ImGui::Text("OBB Collision : NONE");
		}
	}

	ImGui::End();
}
#endif

CarScene::CarScene()
{

}

void CarScene::OnUpdate(uint64_t deltatime)
{
#if GAME_ENABLE_DEBUG_CAMERA
	// F1で通常のCarSceneCameraとDebugFreeCameraを切り替える。
	// 既存CarSceneの描画やDebugUIはそのまま使い、カメラだけ差し替える。
	if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
		const bool debugCameraActive = CameraManager::IsActiveCamera("CarSceneDebugFreeCamera");
		CameraManager::SetActiveCamera(debugCameraActive ? "CarSceneCamera" : "CarSceneDebugFreeCamera");
	}
#endif

	// Active Cameraだけを更新する。通常カメラは空更新、DebugFreeCameraは移動処理を行う。
	CameraManager::Update(deltatime);
}

void CarScene::OnDraw(uint64_t deltatime)
{
	// CameraManager経由でActive CameraのView/ProjectionをRendererへ反映する。
	CameraManager::Draw();

	// 3軸カラー
	Color axiscol[3] = {
		Color(1, 0, 0, 1),
		Color(0, 1, 0, 1),
		Color(0, 1, 1, 1)
	};

	// ========================================
	// world軸を描画
	// ========================================
	for (int cnt = 0; cnt < m_segments.size(); cnt++)
	{
		Matrix4x4 worldmtx = Matrix4x4::Identity;
		m_segments[cnt]->SetWidth(3);
		m_segments[cnt]->Draw(worldmtx, Color(0, 0, 0, 1));
	}

	// ========================================
	// 選択中モデルのメッシュを取得
	// ========================================
	CStaticMesh* mesh = MeshManager::getMesh<CStaticMesh>(m_meshid);

	if (mesh == nullptr)
	{
		return;
	}

	const std::vector<VERTEX_3D>& vertices = mesh->GetVertices();

	if (vertices.empty())
	{
		return;
	}

	// ========================================
	// 頂点からローカルAABBを計算
	// ========================================
	GM31::GE::Collision::BoundingBoxAABB localAABB =
		CalcAABBFromVertices(vertices);

	// ========================================
	// AABB Mode
	// 選択モデル + AABB Boxを描画
	// ========================================
	if (m_BBoxMode == 0)
	{
		// ----------------------------------------
		// 選択モデルのSRT行列を作成
		// ----------------------------------------
		Matrix4x4 modelMtx = CreateSQTMatrix(
			m_Position,
			m_RotationQ,
			m_BoxScale
		);

		// ----------------------------------------
		// 選択モデルのローカル軸を描画
		// ----------------------------------------
		Matrix4x4 axisMtx =
			Matrix4x4::CreateFromQuaternion(m_RotationQ) *
			Matrix4x4::CreateTranslation(m_Position);

		for (int cnt = 0; cnt < m_segments.size(); cnt++)
		{
			m_segments[cnt]->SetWidth(3);
			m_segments[cnt]->Draw(axisMtx, axiscol[cnt]);
		}

		// ----------------------------------------
		// 選択モデルを描画
		// ----------------------------------------
		Renderer::SetWorldMatrix(&modelMtx);

		ShaderManager::Get<CShader>("Shader3D")->SetGPU();
		MeshManager::getRenderer<CStaticMeshRenderer>(m_meshid)->Draw();

		// ----------------------------------------
		// AABB Boxを描画
		// ----------------------------------------
		if (m_shapecube != nullptr)
		{
			GM31::GE::Collision::BoundingBoxAABB drawAABB =
				TransformAABBByMatrix(localAABB, modelMtx);

			Vector3 size = drawAABB.max - drawAABB.min;
			Vector3 center = (drawAABB.min + drawAABB.max) / 2.0f;

			Matrix4x4 aabbMtx = Matrix4x4::CreateTranslation(center);

			m_shapecube->SetSize(size.x, size.y, size.z);
			m_shapecube->Draw(aabbMtx, Color(1, 1, 1, 0.3f));
		}
	}
	else
	{
		// ========================================
		// OBB Mode
		// 赤い車 car000 + 黄色い車 car001
		// OBB Box付き + OBB同士の当たり判定
		// ========================================
		const int redCarIndex = 0;
		const int yellowCarIndex = 1;

		// ========================================
		// ダメージ点滅タイマー更新
		// ========================================
		float deltaTime = ImGui::GetIO().DeltaTime;

		for (int i = 0; i < DEBUG_OBB_NUM; i++)
		{
			if (m_DebugOBBDamageTimer[i] > 0.0f)
			{
				m_DebugOBBDamageTimer[i] -= deltaTime;

				if (m_DebugOBBDamageTimer[i] < 0.0f)
				{
					m_DebugOBBDamageTimer[i] = 0.0f;
				}
			}
		}

		// ----------------------------------------
		// 判定用OBBを作成
		// ----------------------------------------
		DebugOBBData redOBB = CreateDebugOBBData(
			m_DebugOBBMeshID[redCarIndex],
			m_DebugOBBPos[redCarIndex],
			m_DebugOBBQ[redCarIndex],
			m_DebugOBBScale[redCarIndex]
		);

		DebugOBBData yellowOBB = CreateDebugOBBData(
			m_DebugOBBMeshID[yellowCarIndex],
			m_DebugOBBPos[yellowCarIndex],
			m_DebugOBBQ[yellowCarIndex],
			m_DebugOBBScale[yellowCarIndex]
		);

		// ----------------------------------------
		// OBB同士の当たり判定
		// ----------------------------------------
		GM31::GE::Collision::BoundingBoxOBB collisionRedOBB =
			ConvertToCollisionOBB(redOBB);

		GM31::GE::Collision::BoundingBoxOBB collisionYellowOBB =
			ConvertToCollisionOBB(yellowOBB);

		m_OBBHit = GM31::GE::Collision::CollisionOBB(
			collisionRedOBB,
			collisionYellowOBB
		);

		// ========================================
		// 当たった時、当てられた側にダメージ点滅を出す
		// ========================================
		if (m_OBBHit)
		{
			// Edit Carで選んでいる車を「当てる側」とする
			if (m_SelectedDebugOBBIndex == redCarIndex)
			{
				// 赤い車が当てたので、黄色い車を点滅
				m_DebugOBBDamageTimer[yellowCarIndex] = m_OBBDamageFlashTime;
			}
			else if (m_SelectedDebugOBBIndex == yellowCarIndex)
			{
				// 黄色い車が当てたので、赤い車を点滅
				m_DebugOBBDamageTimer[redCarIndex] = m_OBBDamageFlashTime;
			}
		}

		// ----------------------------------------
		// 2台分描画する
		// ----------------------------------------
		DebugOBBData obbList[2] =
		{
			redOBB,
			yellowOBB
		};

		int carIndexList[2] =
		{
			redCarIndex,
			yellowCarIndex
		};

		for (int drawIndex = 0; drawIndex < 2; drawIndex++)
		{
			int carIndex = carIndexList[drawIndex];
			DebugOBBData& obb = obbList[drawIndex];

			if (obb.valid == false)
			{
				continue;
			}

			if (m_DebugOBBMeshID[carIndex].empty())
			{
				continue;
			}

			if (MeshManager::ContainsRenderer(m_DebugOBBMeshID[carIndex]) == false)
			{
				continue;
			}

			// ----------------------------------------
			// 車モデルを描画
			// ----------------------------------------
			Renderer::SetWorldMatrix(&obb.worldMtx);

			ShaderManager::Get<CShader>("Shader3D")->SetGPU();
			MeshManager::getRenderer<CStaticMeshRenderer>(m_DebugOBBMeshID[carIndex])->Draw();

			// ----------------------------------------
			// OBB Boxを描画
			// 当たっている時は赤く強調
			// ----------------------------------------
			if (m_shapecube != nullptr)
			{
				m_shapecube->SetSize(
					obb.localSize.x,
					obb.localSize.y,
					obb.localSize.z
				);

				Matrix4x4 centerMtx =
					Matrix4x4::CreateTranslation(obb.localCenter);

				Matrix4x4 obbBoxMtx =
					centerMtx * obb.worldMtx;

				Color boxColor = Color(1.0f, 1.0f, 1.0f, 0.25f);

				// 通常時のOBB Box色
				if (carIndex == redCarIndex)
				{
					boxColor = Color(1.0f, 0.0f, 0.0f, 0.25f);
				}
				else if (carIndex == yellowCarIndex)
				{
					boxColor = Color(1.0f, 1.0f, 0.0f, 0.25f);
				}

				// ダメージ中なら赤白点滅カラーにする
				if (m_DebugOBBDamageTimer[carIndex] > 0.0f)
				{
					boxColor = CreateDamageFlashColor();
				}

				m_shapecube->Draw(obbBoxMtx, boxColor);
			}

			// ----------------------------------------
			// 軸を描画
			// ----------------------------------------
			Matrix4x4 axisMtx = Matrix4x4::Identity;

			if (carIndex == redCarIndex)
			{
				// 赤い車：world軸を赤い車の位置に表示
				// 回転は反映しない
				axisMtx =
					Matrix4x4::CreateTranslation(m_DebugOBBPos[carIndex]);
			}
			else if (carIndex == yellowCarIndex)
			{
				// 黄色い車：ローカル軸を表示
				// 回転を反映する
				axisMtx =
					Matrix4x4::CreateFromQuaternion(m_DebugOBBQ[carIndex]) *
					Matrix4x4::CreateTranslation(m_DebugOBBPos[carIndex]);
			}

			for (int cnt = 0; cnt < m_segments.size(); cnt++)
			{
				m_segments[cnt]->SetWidth(3);
				m_segments[cnt]->Draw(axisMtx, axiscol[cnt]);
			}
		}
	}
}

void CarScene::OnInit()
{
	// CameraManagerにCarScene用の通常カメラを登録する。
	// 既存m_cameraは急に削除せず、まずはCameraManager側へ同じ初期値を移す。
	if (Camera* carCamera = CameraManager::CreateCamera("CarSceneCamera")) {
		carCamera->SetPosition(Vector3(0, 0, -300));
		carCamera->SetLookat(Vector3(0, 0, 0));
		carCamera->SetUP(Vector3(0, 1, 0));
		CameraManager::SetActiveCamera("CarSceneCamera");
	}

#if GAME_ENABLE_DEBUG_CAMERA
	// Debug/Developでは自由移動カメラも登録する。ReleaseではBuildConfigで無効になる。
	CameraManager::RegisterCamera("CarSceneDebugFreeCamera", std::make_unique<DebugFreeCamera>());
	CameraManager::SetActiveCamera("CarSceneCamera");
#endif


	// ローカル軸表示用線分の初期化
	m_segments[0] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(100, 0, 0));
	m_segments[1] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(0, 100, 0));
	m_segments[2] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(0, 0, 100));

	// AABB表示用のBoxを生成
	m_shapecube = std::make_unique<Box>(1.0f, 1.0f, 1.0f);

	// ========================================
	// 複数OBB表示用の初期値
	// ========================================
	// 赤い車 car000
	m_DebugOBBPos[0] = Vector3(0.0f, 0.0f, 0.0f);
	m_DebugOBBRot[0] = Vector3(0.0f, 0.0f, 0.0f);
	m_DebugOBBScale[0] = Vector3(1.0f, 1.0f, 1.0f);
	m_DebugOBBQ[0] = Quaternion::Identity;

	// 黄色い車 car001
	m_DebugOBBPos[1] = Vector3(80.0f, 0.0f, 0.0f);
	m_DebugOBBRot[1] = Vector3(0.0f, 0.0f, 0.0f);
	m_DebugOBBScale[1] = Vector3(1.0f, 1.0f, 1.0f);
	m_DebugOBBQ[1] = Quaternion::Identity;

	// ========================================
	// 複数OBB用クオータニオン初期化
	// ========================================
	for (int i = 0; i < DEBUG_OBB_NUM; i++)
	{
		m_DebugOBBQ[i] = Quaternion::Identity;
		m_DebugOBBPrevRot[i] = Vector3(0.0f, 0.0f, 0.0f);
	}

	// 行列の初期化
	m_RotationMtx = Matrix4x4::Identity;
	m_ScaleMtx = Matrix4x4::Identity;

	// クオータニオンに単位クオータニオンをセット
	m_RotationQ = Quaternion::Identity;

	// シェーダを生成
	std::unique_ptr<CShader> shader{};
	shader = std::make_unique<CShader>();
	shader->Create(
		"shader/vertexLightingVS.hlsl",			// 頂点シェーダー
		"shader/vertexLightingPS.hlsl"			// ピクセルシェーダー
	);
	ShaderManager::Register<CShader>("Shader3D", std::move(shader));

	// メッシュを生成
	std::unique_ptr<CStaticMesh> mesh{};
	mesh = std::make_unique<CStaticMesh>();
	mesh->Load(g_loadmodel[0].filename, g_loadmodel[0].texdirectoryname);

	// メッシュレンダラを生成
	std::unique_ptr<CStaticMeshRenderer> meshrenderer{};
	meshrenderer = std::make_unique<CStaticMeshRenderer>();
	meshrenderer->Init(*mesh.get());

	m_meshid = getfilename(g_loadmodel[0].filename);

	MeshManager::RegisterMesh<CStaticMesh>(m_meshid, std::move(mesh));
	MeshManager::RegisterMeshRenderer<CStaticMeshRenderer>(m_meshid, std::move(meshrenderer));

	// ========================================
	// 複数OBB表示用の車モデルを登録
	// car000 / car001 / car002 を色違い車として使う
	// ========================================
	LoadModelIfNeeded(0, m_DebugOBBMeshID[0]); // car000.x
	LoadModelIfNeeded(1, m_DebugOBBMeshID[1]); // car001.x
	LoadModelIfNeeded(2, m_DebugOBBMeshID[2]); // car002.x


	// クオータニオンから回転行列
#if GAME_ENABLE_DEBUG_UI
	m_debugCallbackIds.push_back(DebugUI::RedistDebugFunction([this]() {
		debugRubikCubeLocalRotation();
		}));

	// モデル選択
	m_debugCallbackIds.push_back(DebugUI::RedistDebugFunction([this]() {
		debugModelSelect();
		}));
	// カメラ切り替え状態
	m_debugCallbackIds.push_back(DebugUI::RedistDebugFunction([]() {
		ImGui::Begin("CarScene Camera");
		ImGui::Text("Active Camera: %s", CameraManager::GetActiveCameraName().c_str());
#if GAME_ENABLE_DEBUG_CAMERA
		ImGui::Text("F1: CarSceneCamera / CarSceneDebugFreeCamera");
#endif
		const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
		const Vector3 cameraLookat = CameraManager::GetActiveCameraLookat();
		ImGui::Text("Position: %.1f, %.1f, %.1f", cameraPosition.x, cameraPosition.y, cameraPosition.z);
		ImGui::Text("Lookat: %.1f, %.1f, %.1f", cameraLookat.x, cameraLookat.y, cameraLookat.z);
		ImGui::End();
		}));
#endif

}


void CarScene::OnDispose()
{
#if GAME_ENABLE_DEBUG_UI
	for (auto id : m_debugCallbackIds)
	{
		DebugUI::RemoveDebugFunction(id);
	}
	m_debugCallbackIds.clear();
#endif

#if GAME_ENABLE_DEBUG_CAMERA
	// Scene終了時にDebugFreeCameraを解除し、次Sceneへ開発用カメラを残さない。
	CameraManager::RemoveCamera("CarSceneDebugFreeCamera");
#endif

	// Scene終了時に通常カメラも解除する。
	CameraManager::RemoveCamera("CarSceneCamera");
}







