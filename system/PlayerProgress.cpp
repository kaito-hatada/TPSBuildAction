#include "system/PlayerProgress.h"
#include "DebugOutputPath.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "system/CDirectInput.h"

namespace
{
constexpr const char* kProgressFileName = "PlayerProgress.txt";
// 自走検証で起動した時は本物の記録を読まない・書かない(テストの結果が前のテストに左右されないように)。
const std::string kAutomationProgressFileName = DebugOutput::Path("PlayerProgress.txt");
constexpr int kProgressFileVersion = 1;
}

const char* PlayerProgress::GetFileName()
{
    return CDirectInput::IsAutomationLaunch() ? kAutomationProgressFileName.c_str() : kProgressFileName;
}

void PlayerProgress::EnsureLoaded()
{
    if (!s_loaded) {
        Reload();
    }
}

void PlayerProgress::Reload()
{
    s_loaded = true;
    s_tutorialCompleted = false;

    // ファイルが無い・読めない時は「まだクリアしていない」。
    std::ifstream file(GetFileName());
    std::string key;
    while (file >> key) {
        if (key == "TutorialCompleted") {
            int value = 0;
            if (file >> value) {
                s_tutorialCompleted = (value != 0);
            }
        }
        else {
            std::string ignored;
            std::getline(file, ignored);
        }
    }
}

bool PlayerProgress::Save()
{
    if (CDirectInput::IsAutomationLaunch()) {
        std::error_code error;
        std::filesystem::create_directories(DebugOutput::Dir(), error);
    }
    std::ofstream file(GetFileName(), std::ios::trunc);
    if (!file) {
        return false;
    }
    file << "Version " << kProgressFileVersion << '\n';
    file << "TutorialCompleted " << (s_tutorialCompleted ? 1 : 0) << '\n';
    return true;
}

bool PlayerProgress::IsTutorialCompleted()
{
    EnsureLoaded();
    return s_tutorialCompleted;
}

void PlayerProgress::MarkTutorialCompleted()
{
    EnsureLoaded();
    s_tutorialCompleted = true;
    Save();
}

void PlayerProgress::Reset()
{
    s_loaded = true;
    s_tutorialCompleted = false;
    Save();
}
