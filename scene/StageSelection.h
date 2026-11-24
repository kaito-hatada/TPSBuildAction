#pragma once

#include <string>

#include "system/PlayerProgress.h"
#include "system/PresentationMode.h"

// -----------------------------
//  Selected stage shared from StageSelectScene to GameScene.
//  Scene transitions keep using existing string scene names.
// -----------------------------
enum class StageId
{
    Tutorial,   // 通しのチュートリアル(TutorialStageLayout.txt + .objects.txt)。一覧には出さない(自動テスト・エディタ用)
    Prototype,  // 最初に作ったチュートリアル(StageLayout.txt。A〜D の4ゾーン)
    FreeBuild,
    Stage1,     // 応用ステージ(Stage1Layout.txt + .objects.txt)。チュートリアル3 の次に遊ぶ
    Tutorial1,  // チュートリアル1 移動(Tutorial1Layout.txt + .objects.txt)
    Tutorial2,  // チュートリアル2 建築
    Tutorial3   // チュートリアル3 編集
};

// 自走検証・ログ・DebugStage.txt で使う名前。
inline const char* GetStageDebugName(StageId stageId)
{
    switch (stageId) {
    case StageId::FreeBuild: return "FreeBuild";
    case StageId::Prototype: return "Prototype";
    case StageId::Stage1:    return "Stage1";
    case StageId::Tutorial1: return "Tutorial1";
    case StageId::Tutorial2: return "Tutorial2";
    case StageId::Tutorial3: return "Tutorial3";
    case StageId::Tutorial:
    default:                 return "Tutorial";
    }
}

inline bool TryParseStageDebugName(const std::string& name, StageId& outStageId)
{
    const StageId all[] = {
        StageId::Tutorial, StageId::Prototype, StageId::FreeBuild, StageId::Stage1,
        StageId::Tutorial1, StageId::Tutorial2, StageId::Tutorial3 };
    for (StageId stageId : all) {
        if (name == GetStageDebugName(stageId)) {
            outStageId = stageId;
            return true;
        }
    }
    return false;
}

// 画面に出すステージ名(ステージセレクトの一覧・クリア画面の「次のステージへ」)。
inline const char* GetStageDisplayName(StageId stageId)
{
    switch (stageId) {
    case StageId::Tutorial1: return reinterpret_cast<const char*>(u8"チュートリアル1　移動");
    case StageId::Tutorial2: return reinterpret_cast<const char*>(u8"チュートリアル2　建築");
    case StageId::Tutorial3: return reinterpret_cast<const char*>(u8"チュートリアル3　編集");
    case StageId::Stage1:    return reinterpret_cast<const char*>(u8"ステージ1");
    case StageId::Prototype: return reinterpret_cast<const char*>(u8"プロトタイプステージ");
    case StageId::FreeBuild: return reinterpret_cast<const char*>(u8"フリービルドステージ");
    case StageId::Tutorial:
    default:                 return reinterpret_cast<const char*>(u8"チュートリアルステージ");
    }
}

// クリアした後に続けて遊ぶステージ(チュートリアル1 → 2 → 3 → ステージ1)。無ければ false。
inline bool TryGetNextStageId(StageId cleared, StageId& outNext)
{
    switch (cleared) {
    case StageId::Tutorial1: outNext = StageId::Tutorial2; return true;
    case StageId::Tutorial2: outNext = StageId::Tutorial3; return true;
    case StageId::Tutorial3: outNext = StageId::Stage1;    return true;
    default:                 return false;
    }
}

// ステージセレクトで選べるか。初めて遊ぶ時はチュートリアル1 とフリービルドだけ選べ、
// 1〜3 を一度通しでクリアすると、チュートリアル2・3・ステージ1・プロトタイプも選べる
// (2026-11-24 依頼者。初めて遊ぶ人は、チュートリアル1 から順に遊ぶか、フリービルドで自由に遊ぶ)。
inline bool IsStageUnlocked(StageId stageId)
{
    // 審査会モードは記録に関係なく、毎回チュートリアル1 だけ選べる(docs/審査会モード_仕様書.md)。
    if (PresentationMode::IsActive()) {
        return stageId == StageId::Tutorial1;
    }
    if (stageId == StageId::Tutorial1 || stageId == StageId::FreeBuild) {
        return true;
    }
    return PlayerProgress::IsTutorialCompleted();
}

class StageSelection final
{
public:
    static void SetSelectedStageId(StageId stageId)
    {
        s_selectedStageId = stageId;
    }

    // クリア画面の「次のステージへ」で始める時に呼ぶ。GameScene はこの印を見て、
    // 自走検証の DebugStage.txt で開くステージを上書きしない(続けて遊ぶ流れを確かめられるように)。
    static void BeginNextStageFromClear(StageId stageId)
    {
        s_selectedStageId = stageId;
        s_continuedFromClear = true;
    }

    // 印を読んで消す(GameScene の初期化で1回だけ呼ぶ)。
    static bool ConsumeContinuedFromClear()
    {
        const bool continued = s_continuedFromClear;
        s_continuedFromClear = false;
        return continued;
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

    // エディタの Play でチュートリアル1〜3 をクリアし「次のステージへ」を選んだ時に呼ぶ。
    // 次のステージをエディタで開き直し、読み終えたらすぐ Play を始める(本編の 1 → 2 → 3 の流れを試せるように)。
    static void BeginEditorChainPlay(StageId stageId, int maxPanel = 0)
    {
        s_selectedStageId = stageId;
        s_stageEditorEditor = true;
        s_editorChainPlay = true;
        s_editorChainMaxPanel = maxPanel;
    }

    // 続けて進む時の、前のステージのパネルの最大化(F11 / Shift+F11)。読んだら消す(2026-11-11 依頼者指摘: 引き継ぐ)。
    static int TakeEditorChainMaxPanel()
    {
        const int value = s_editorChainMaxPanel;
        s_editorChainMaxPanel = 0;
        return value;
    }

    // GameScene の初期化で、自走検証の DebugStage.txt で開くステージを上書きしないかを見る(消さない)。
    static bool IsEditorChainPlayPending()
    {
        return s_editorChainPlay;
    }

    // 印を読んで消す(エディタの初期化で1回だけ呼ぶ)。
    static bool ConsumeEditorChainPlay()
    {
        const bool pending = s_editorChainPlay;
        s_editorChainPlay = false;
        return pending;
    }

    static bool IsStageEditorEditor()
    {
        return s_stageEditorEditor;
    }

private:
    static inline StageId s_selectedStageId = StageId::Tutorial;
    static inline bool s_continuedFromClear = false;
    static inline bool s_editorChainPlay = false;
    static inline int s_editorChainMaxPanel = 0;
    static inline bool s_stageEditerRuntime = false;
    static inline std::string s_runtimeStageLayoutFileName;
    static inline bool s_stageEditorEditor = false;
};
