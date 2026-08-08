#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include "Camera.h"
#include "commontypes.h"
#include "noncopyable.h"

class CameraManager : NonCopyable {
public:
    static void Init();
    static void Dispose();

    static Camera* CreateCamera(const std::string& name);
    static bool RegisterCamera(const std::string& name, std::unique_ptr<Camera> camera);
    static bool RemoveCamera(const std::string& name);
    static void ClearCameras();

    static bool SetActiveCamera(const std::string& name);
    static Camera* GetActiveCamera();
    static const Camera* GetActiveCameraConst();
    static const std::string& GetActiveCameraName();
    static bool IsActiveCamera(const std::string& name);

    static Camera* FindCamera(const std::string& name);
    static const Camera* FindCameraConst(const std::string& name);
    static bool ContainsCamera(const std::string& name);
    static std::size_t GetCameraCount();

    static void Update(uint64_t deltatime);
    static void Draw();

    static Matrix4x4 GetViewMatrix();
    static Matrix4x4 GetProjectionMatrix();
    static Vector3 GetActiveCameraPosition();
    static Vector3 GetActiveCameraLookat();

private:
    // CameraManagerが所有するCamera一覧。Scene側には非所有ポインタだけを返す。
    static inline std::unordered_map<std::string, std::unique_ptr<Camera>> m_cameras{};

    // 現在RendererへView/Projectionを流すCamera名。
    static inline std::string m_activeCameraName{};
};


