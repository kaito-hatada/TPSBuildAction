#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "system/IScene.h"
#include "GameObject/Core/GameObject.h"


class SceneBase : public IScene {
    // PlayerFactoryはSceneにPlayerを生成するため、CreateGameObjectだけ使えるよう許可する。
    friend class PlayerFactory;

public:
    SceneBase() = default;
    ~SceneBase() override = default;

    // ISceneの入口を固定し、初期化済み状態やdispose漏れをSceneBase側で管理する。
    // 派生Sceneでinit/update/draw/disposeを直接overrideさせず、On系関数だけを実装させる。
    // これにより、Sceneごとの初期化状態チェックを共通化できる。
    void init() final;
    void update(uint64_t deltatime) final;
    void draw(uint64_t deltatime) final;
    void dispose() final;

    // SceneManagerやデバッグ表示から、Sceneが有効状態か確認するための参照用関数。
    bool IsInitialized() const { return m_initialized; }

protected:
    // 派生Sceneは必要な処理だけOn系関数へ実装する。
    // 例: TitleSceneならOnUpdateにタイトル操作、OnDrawにタイトル描画を書く。
    virtual void OnInit() {}
    virtual void OnUpdate(uint64_t deltatime) {}
    virtual void OnDraw(uint64_t deltatime) {}
    // GameObjectを全部描いた後に呼ばれる(半透明の物をまとめて最後に描く用)。
    virtual void OnDrawAfterGameObjects(uint64_t deltatime) {}
    virtual void OnDispose() {}

    GameObject* CreateGameObject(const std::string& name);
    GameObject* FindGameObject(const std::string& name);
    const GameObject* FindGameObject(const std::string& name) const;

    void UpdateGameObjects(uint64_t deltatime);
    void DrawGameObjects(uint64_t deltatime);
    // ShadowMapの影パス専用。全GameObjectのDrawShadowCastersを呼ぶ。
    void DrawShadowCasters(uint64_t deltatime);
    void SetGameObjectUpdateEnabled(bool enabled) { m_gameObjectUpdateEnabled = enabled; }
    // StageEditerのように、Scene側が独自のカメラ/RenderTargetでGameObjectを
    // 描き分けたいフレームでは、SceneBaseの自動一括描画を止められるようにする。
    void SetGameObjectDrawEnabled(bool enabled) { m_gameObjectDrawEnabled = enabled; }

    std::size_t GetGameObjectCount() const { return m_gameObjects.size(); }

private:
    void DestroyRequestedGameObjects();
    void ShutdownAllGameObjects();

    // init済みかどうかをSceneBase側で管理する。
    // 二重init、未init状態でのupdate/draw、二重disposeを避けるために使う。
    bool m_initialized = false;

    // Sceneが所有するGameObject群。所有権はSceneBaseに集約する。
    std::vector<std::unique_ptr<GameObject>> m_gameObjects;

    // Pauseメニューなど、Scene固有UIだけ動かしたいフレームでGameObject更新を止める。
    bool m_gameObjectUpdateEnabled = true;

    // StageEditerがSceneView/GameViewへ自前で描画するフレームで、SceneBaseの
    // 一括描画(バックバッファへのフルスクリーン描画)を止めるための印。
    bool m_gameObjectDrawEnabled = true;

    // GameObject名が重複しても内部識別できるよう、生成順に一意IDを発行する。
    uint64_t m_nextGameObjectId = 1;
};




