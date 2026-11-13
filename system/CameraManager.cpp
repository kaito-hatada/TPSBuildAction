// -----------------------------
//  カメラを名前で登録し、今使うカメラ(アクティブ)を切り替える。
//  TPSCamera・CueCamera・自由カメラ・審査会モードの観察カメラなどを、この1か所で切り替える。
// -----------------------------

#include "CameraManager.h"

void CameraManager::Init()
{
    // ゲーム開始時に前回実行のCamera状態が残らないよう、管理状態を初期化する。
    ClearCameras();
}

void CameraManager::Dispose()
{
    // ゲーム終了時に所有CameraのDisposeを呼び、Camera一覧を空にする。
    ClearCameras();
}

Camera* CameraManager::CreateCamera(const std::string& name)
{
    // 標準Cameraを生成して登録するための簡易関数。
    // 生成直後からScene側で位置や注視点を設定できるよう、生ポインタを非所有で返す。
    auto camera = std::make_unique<Camera>();
    Camera* rawCamera = camera.get();

    if (!RegisterCamera(name, std::move(camera))) {
        return nullptr;
    }

    return rawCamera;
}

bool CameraManager::RegisterCamera(const std::string& name, std::unique_ptr<Camera> camera)
{
    // 空名やnullptrを登録しないことで、Active Cameraの参照先を安全に保つ。
    if (name.empty() || !camera) {
        return false;
    }

    // 登録時にCameraの初期化を済ませる。既存Camera::Initは空でも、将来の拡張に備える。
    camera->Init();

    // 同名Cameraがある場合は置き換える。置き換え前にDisposeしてリソース解放順を明確にする。
    auto it = m_cameras.find(name);
    if (it != m_cameras.end() && it->second) {
        it->second->Dispose();
    }

    m_cameras[name] = std::move(camera);

    // Active Cameraが未設定なら、最初に登録されたCameraを自動でActiveにする。
    if (m_activeCameraName.empty()) {
        m_activeCameraName = name;
    }

    return true;
}

bool CameraManager::RemoveCamera(const std::string& name)
{
    // 指定名のCameraだけを削除する。Scene終了時の局所的な後片付けで使う。
    auto it = m_cameras.find(name);
    if (it == m_cameras.end()) {
        return false;
    }

    if (it->second) {
        it->second->Dispose();
    }

    m_cameras.erase(it);

    // Active Cameraを消した場合は、残っているCameraを次のActiveにする。
    if (m_activeCameraName == name) {
        m_activeCameraName.clear();
        if (!m_cameras.empty()) {
            m_activeCameraName = m_cameras.begin()->first;
        }
    }

    return true;
}

void CameraManager::ClearCameras()
{
    // 所有中のCameraをすべてDisposeしてから破棄する。
    for (auto& cameraPair : m_cameras) {
        if (cameraPair.second) {
            cameraPair.second->Dispose();
        }
    }

    m_cameras.clear();
    m_activeCameraName.clear();
}

bool CameraManager::SetActiveCamera(const std::string& name)
{
    // 未登録CameraをActiveにしない。呼び出し側は戻り値で切り替え成功を確認できる。
    if (!ContainsCamera(name)) {
        return false;
    }

    m_activeCameraName = name;
    return true;
}

Camera* CameraManager::GetActiveCamera()
{
    // 現在のActive Cameraを非所有ポインタで返す。存在しない場合はnullptrを返す。
    return FindCamera(m_activeCameraName);
}

const Camera* CameraManager::GetActiveCameraConst()
{
    // const文脈からActive Cameraを参照するための関数。
    return FindCameraConst(m_activeCameraName);
}

const std::string& CameraManager::GetActiveCameraName()
{
    // DebugUIやログ表示で現在のActive Camera名を確認するための参照を返す。
    return m_activeCameraName;
}

bool CameraManager::IsActiveCamera(const std::string& name)
{
    // 指定Cameraが現在Activeか確認する。DebugFreeCamera切り替え表示で使用する。
    return m_activeCameraName == name;
}

Camera* CameraManager::FindCamera(const std::string& name)
{
    // Camera名から所有Cameraを探し、所有権を渡さずに参照だけ返す。
    auto it = m_cameras.find(name);
    if (it == m_cameras.end()) {
        return nullptr;
    }

    return it->second.get();
}

const Camera* CameraManager::FindCameraConst(const std::string& name)
{
    // const文脈からCamera名検索を行うための関数。
    auto it = m_cameras.find(name);
    if (it == m_cameras.end()) {
        return nullptr;
    }

    return it->second.get();
}

bool CameraManager::ContainsCamera(const std::string& name)
{
    // 登録済みCamera名かどうかを確認する。
    return m_cameras.find(name) != m_cameras.end();
}

std::size_t CameraManager::GetCameraCount()
{
    // DebugUIなどで管理中Camera数を確認するための関数。
    return m_cameras.size();
}

void CameraManager::Update(uint64_t deltatime)
{
    // Active Cameraだけを更新する。DebugFreeCameraなど派生Cameraへdelta timeを渡す。
    if (auto* camera = GetActiveCamera()) {
        camera->Update(deltatime);
    }
}

void CameraManager::Draw()
{
    // Active CameraのView/Projectionを計算し、Rendererへ反映する。
    // 既存Camera::Drawの責務をそのまま使うことで、Renderer側の変更を避ける。
    if (auto* camera = GetActiveCamera()) {
        camera->Draw();
    }
}

Matrix4x4 CameraManager::GetViewMatrix()
{
    // Active CameraのView Matrixを返す。未設定なら単位行列を返してクラッシュを避ける。
    if (const auto* camera = GetActiveCameraConst()) {
        return camera->GetViewMatrix();
    }

    return Matrix4x4::Identity;
}

Matrix4x4 CameraManager::GetProjectionMatrix()
{
    // Active CameraのProjection Matrixを返す。未設定なら単位行列を返してクラッシュを避ける。
    if (const auto* camera = GetActiveCameraConst()) {
        return camera->GetProjMatrix();
    }

    return Matrix4x4::Identity;
}

Vector3 CameraManager::GetActiveCameraPosition()
{
    // DebugUIやカメラ制御で現在位置を確認するための関数。
    if (const auto* camera = GetActiveCameraConst()) {
        return camera->GetPosition();
    }

    return Vector3(0.0f, 0.0f, 0.0f);
}

Vector3 CameraManager::GetActiveCameraLookat()
{
    // DebugUIやカメラ制御で注視点を確認するための関数。
    if (const auto* camera = GetActiveCameraConst()) {
        return camera->GetLookat();
    }

    return Vector3(0.0f, 0.0f, 0.0f);
}




