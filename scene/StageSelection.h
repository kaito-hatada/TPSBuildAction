#pragma once

#include <string>

// -----------------------------
//  Selected stage shared from StageSelectScene to GameScene.
//  Scene transitions keep using existing string scene names.
// -----------------------------
enum class StageId
{
    Tutorial,   // 新チュートリアル(TutorialStageLayout.txt + .objects.txt)
    Prototype,  // 最初に作ったチュートリアル(StageLayout.txt。A〜D の4ゾーン)
    FreeBuild,
    Stage1      // 応用ステージ(Stage1Layout.txt + .objects.txt)。チュートリアルの次に遊ぶ
};

class StageSelection final
{
public:
    static void SetSelectedStageId(StageId stageId)
    {
        s_selectedStageId = stageId;
    }

    static StageId GetSelectedStageId()
    {
        return s_selectedStageId;
    }

    static void BeginStageEditerRuntime(StageId stageId, const std::string& runtimeStageLayoutFileName)
    {
        s_selectedStageId = stageId;
        s_stageEditerRuntime = true;
        s_runtimeStageLayoutFileName = runtimeStageLayoutFileName;
    }

    static void ClearStageEditerRuntime()
    {
        s_stageEditerRuntime = false;
        s_runtimeStageLayoutFileName.clear();
    }

    static bool IsStageEditerRuntime()
    {
        return s_stageEditerRuntime;
    }

    static const std::string& GetRuntimeStageLayoutFileName()
    {
        return s_runtimeStageLayoutFileName;
    }

    // -----------------------------
    //  StageEditer(SceneView/GameView 同時表示エディタ)モード。
    //  GameScene が起動時にこのフラグを見て、通常のフルスクリーン描画ではなく
    //  エディタUI(StageEditorController)を立ち上げる。Runtime(旧: ファイルコピー方式)
    //  とは別系統で、編集内容は Apply To Stage を確定するまでメモリ内に留める。
    // -----------------------------
    static void EnterStageEditorEditor(StageId stageId)
    {
        s_selectedStageId = stageId;
        s_stageEditorEditor = true;
    }

    static void ClearStageEditorEditor()
    {
        s_stageEditorEditor = false;
    }

    static bool IsStageEditorEditor()
    {
        return s_stageEditorEditor;
    }

private:
    static inline StageId s_selectedStageId = StageId::Tutorial;
    static inline bool s_stageEditerRuntime = false;
    static inline std::string s_runtimeStageLayoutFileName;
    static inline bool s_stageEditorEditor = false;
};
