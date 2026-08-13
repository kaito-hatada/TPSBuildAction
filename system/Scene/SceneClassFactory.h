#pragma once
#include <cassert>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include "system/IScene.h"

class SceneClassFactory {
public:
    // Scene名から実際のSceneインスタンスを作るための関数型。
    // 例: "CarScene" -> std::make_unique<CarScene>()
    using SceneCreatorFunc = std::function<std::unique_ptr<IScene>()>;

    static SceneClassFactory& getInstance()
    {
        // Scene登録情報はプロジェクト全体で1つだけ持つ。
        // REGISTER_CLASSで静的に登録されたSceneをここから生成する。
        static SceneClassFactory instance;
        return instance;
    }

    // Scene名と生成関数を登録する。REGISTER_CLASSから自動で呼ばれる。
    void registerClass(const std::string& name, SceneCreatorFunc func)
    {
        // 同じ名前で登録された場合は後の登録で上書きされる。
        // Scene名の重複は追跡しにくいため、新規Scene追加時は名前の重複に注意する。
        registry[name] = std::move(func);
    }

    // 指定Scene名が登録済みか確認する。
    bool contains(const std::string& name) const
    {
        return registry.find(name) != registry.end();
    }

    // 登録済みSceneを生成する。未登録名の場合はnullptrを返す。
    std::unique_ptr<IScene> create(const std::string& name) const
    {
        auto it = registry.find(name);
        if (it == registry.end()) {
            // Debug/Developではassertで早期に気付けるようにする。
            // Releaseではassertが無効になるため、nullptrを返してSceneManager側で現在Sceneを維持する。
            assert(false && "SceneClassFactory: scene name is not registered.");
            return nullptr;
        }

        // 生成関数はunique_ptrを返すため、所有権は呼び出し元のSceneManagerへ移る。
        auto scene = it->second();
        assert(scene && "SceneClassFactory: scene creator returned nullptr.");
        return scene;
    }

private:
    // 登録名と生成関数の対応表。
    // SceneManagerはこの表を直接触らず、create経由でSceneを生成する。
    std::unordered_map<std::string, SceneCreatorFunc> registry;
};

// SceneクラスをFactoryへ自動登録するためのマクロ。
// 各Sceneのヘッダーまたはcppに REGISTER_CLASS(SceneName) を書くと、
// プログラム開始時に "SceneName" という文字列で生成できるようになる。
#define REGISTER_CLASS(CLASSNAME) \
    namespace { \
        struct CLASSNAME##Registrar { \
            CLASSNAME##Registrar() { \
                SceneClassFactory::getInstance().registerClass(#CLASSNAME, []() { \
                    return std::make_unique<CLASSNAME>(); \
                }); \
            } \
        }; \
        static CLASSNAME##Registrar global_##CLASSNAME##_registrar; \
    }
