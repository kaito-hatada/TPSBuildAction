#include "system/Scene/SceneBase.h"
#include "GameObject/Core/GameObject.h"
#include "system/BoxDrawRecorder.h"
#include "system/FrameProfiler.h"

#include <algorithm>
#include <chrono>

void SceneBase::init()
{
    if (m_initialized) {
        // すでに初期化済みなら、Scene固有のOnInitを二重実行しない。
        return;
    }

    // 派生Scene側の初期化処理を呼び、その後に初期化済みにする。
    OnInit();
    m_initialized = true;
}

void SceneBase::update(uint64_t deltatime)
{
    if (!m_initialized) {
        // 初期化されていないSceneは更新しない。
        // Scene切り替え失敗時などの防御として置いている。
        return;
    }

    // Scene固有の更新を先に行う。ここでGameObject生成やDestroy予約を出せる。
    OnUpdate(deltatime);

    if (m_gameObjectUpdateEnabled) {
        // SceneBaseが所有しているGameObjectをまとめて更新する。
        UpdateGameObjects(deltatime);
    }

    // Update中にDestroy予約されたGameObjectは、Update完了後にまとめて削除する。
    DestroyRequestedGameObjects();
}

void SceneBase::draw(uint64_t deltatime)
{
    if (!m_initialized) {
        // 初期化されていないSceneは描画しない。
        return;
    }

    // Scene固有の描画を先に行い、その後でGameObjectの描画処理を流す。
    OnDraw(deltatime);
    if (m_gameObjectDrawEnabled) {
        DrawGameObjects(deltatime);
        OnDrawAfterGameObjects(deltatime);
    }
}

void SceneBase::dispose()
{
    if (!m_initialized) {
        // disposeの二重呼び出しを防ぐ。
        return;
    }

    // 派生Scene側の終了処理を先に呼ぶ。
    // Sceneが保持しているGameObject参照を使った後片付けをここで行えるようにするため。
    OnDispose();

    // SceneBaseが所有するGameObjectは最後にまとめてShutdownして破棄する。
    ShutdownAllGameObjects();

    m_initialized = false;
}

GameObject* SceneBase::CreateGameObject(const std::string& name)
{
    // GameObjectの所有権はSceneBaseが持ち、呼び出し側には非所有ポインタだけを返す。
    auto gameObject = std::make_unique<GameObject>(name, m_nextGameObjectId++);
    GameObject* rawGameObject = gameObject.get();

    // 生成直後にInitializeして、TransformComponentをすぐ使える状態にする。
    rawGameObject->Initialize();

    m_gameObjects.push_back(std::move(gameObject));
    return rawGameObject;
}

GameObject* SceneBase::FindGameObject(const std::string& name)
{
    // 名前でGameObjectを探す。名前が重複している場合は先に生成されたものを返す。
    for (auto& gameObject : m_gameObjects) {
        if (gameObject->GetName() == name) {
            return gameObject.get();
        }
    }
    return nullptr;
}

const GameObject* SceneBase::FindGameObject(const std::string& name) const
{
    // constなDebug表示や確認処理からも名前検索できるようにする。
    for (const auto& gameObject : m_gameObjects) {
        if (gameObject->GetName() == name) {
            return gameObject.get();
        }
    }
    return nullptr;
}

void SceneBase::UpdateGameObjects(uint64_t deltatime)
{
    // GameObject自身がActive/Destroy状態を見て、必要なComponentだけを更新する。
    FrameProfiler::CpuScope scope(FrameProfiler::Cpu::UpdateObjects);
    // FPS の計測を出している間は、GameObject ごとの時間も測る(名前の末尾の番号を除いてまとめる)。
    const bool timeObjects = FrameProfiler::IsObjectTimingEnabled();
    for (auto& gameObject : m_gameObjects) {
        if (!timeObjects) {
            gameObject->Update(deltatime);
            continue;
        }
        const auto start = std::chrono::steady_clock::now();
        gameObject->Update(deltatime);
        FrameProfiler::AddObjectTime(gameObject->GetName(), false,
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    }
}

void SceneBase::DrawGameObjects(uint64_t deltatime)
{
    // GameObject自身がActive/Destroy状態を見て、必要なComponentだけを描画する。
    FrameProfiler::CpuScope cpuScope(FrameProfiler::Cpu::DrawObjects);
    FrameProfiler::GpuScope gpuScope(FrameProfiler::Gpu::Objects);
    const bool timeObjects = FrameProfiler::IsObjectTimingEnabled();
    for (auto& gameObject : m_gameObjects) {
        if (BoxDrawRecorder::IsRecording()) {
            BoxDrawRecorder::SetCurrentObjectName(gameObject->GetName());   // 自走検証: どの物が描いた箱か
        }
        if (!timeObjects) {
            gameObject->Draw(deltatime);
            continue;
        }
        const auto start = std::chrono::steady_clock::now();
        gameObject->Draw(deltatime);
        FrameProfiler::AddObjectTime(gameObject->GetName(), true,
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count());
    }
    if (BoxDrawRecorder::IsRecording()) {
        BoxDrawRecorder::SetCurrentObjectName("(after objects)");
    }
}

void SceneBase::DrawShadowCasters(uint64_t deltatime)
{
    // GameObject自身がActive/Destroy状態とCastsShadow()を見て、影を落とすComponentだけを描画する。
    for (auto& gameObject : m_gameObjects) {
        gameObject->DrawShadowCasters(deltatime);
    }
}

void SceneBase::DestroyRequestedGameObjects()
{
    // Update中にvectorを直接変更しないため、Destroy予約済みだけをここでまとめて取り除く。
    std::erase_if(m_gameObjects, [](const std::unique_ptr<GameObject>& gameObject) {
        if (!gameObject->IsDestroyRequested()) {
            return false;
        }

        gameObject->Shutdown();
        return true;
    });
}

void SceneBase::ShutdownAllGameObjects()
{
    // Scene終了時はActive状態やDestroy予約に関係なく、所有GameObjectを全て終了する。
    for (auto& gameObject : m_gameObjects) {
        gameObject->Shutdown();
    }

    m_gameObjects.clear();
    m_nextGameObjectId = 1;
}


