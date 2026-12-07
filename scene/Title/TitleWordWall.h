#pragma once

// -----------------------------
//  タイトル名「REACH THE / BUILZON」を、壁の建築と編集で出す(2026-12-07 依頼者決定)。
//  ① 壁を左から右へ並べる → ② 文字の所の壁を編集して、開けた穴だけで文字を書く
//  → ③ 字が順に光り、板が白く光って、同じ所で板がゲームのロゴ(絵)に変わる(板は隠す)。
//  ④ の道の演出(TitleBuildShow)が終わったら、ロゴをフェードで消して最初へ戻る。
//  文字の1ドット = 編集の1マス(壁1枚 = 3×3 マス)。文字1つは横に壁2枚・縦に壁3枚。
//  どの壁の開け方も、ゲームで決められる形(全部は開けない・縦2マスの穴がある・宙に浮く所が無い)にしてある。
//  そのため横の線は2マスの太さで壁の段の中に収め、O・A・R・B はふちの一部を残す(ステンシル文字)。
//  ピースは見た目だけ(BuildingManager に入れない)。docs/タイトル画面_仕様書.md §7
// -----------------------------

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "system/commontypes.h"
#include "system/imgui/imgui.h"

class GameObject;
class BuildingPieceComponent;
class TitleParticles;
class CSprite;

class TitleWordWall
{
public:
    using SpawnFunction = std::function<GameObject*(const char* name)>;

    TitleWordWall();
    ~TitleWordWall();

    void Init(const SpawnFunction& spawn);
    // ① から始め直す。
    void Restart();
    void Update(float dt, TitleParticles& particles, uint32_t& randomState);
    // ③ の光(画面に重ねる 2D)。
    void DrawOverlay(ImDrawList* drawList, const Matrix4x4& view, const Matrix4x4& projection,
                     float screenWidth, float screenHeight) const;
    // ③ の後に板と入れ替えるロゴ(板と同じ奥行きの絵。手前の扉・キャラは前に見える)。
    void DrawLogo();
    // ロゴの O の真ん中にはめた壁の下の方(④ でキャラが編集して穴を開ける)と、その壁の下の端の真ん中(ロゴが落ち着いた時)。
    BuildingPieceComponent* GetLogoDoorWall() const { return m_logoDoors[0].component; }
    Vector3 GetLogoDoorBottom() const;

    // ③ まで終わったか(④ の道の演出を始めてよいか)。
    bool IsComplete() const;
    // 壁を崩し始める(④ が終わった時)。
    void BeginCollapse(uint32_t& randomState);
    // ④ の道が崩れる時、O の真ん中の壁も赤くして(予告)、根元に近い下の壁から順に崩す(ゲームの崩れる順と同じ)。
    void WarnLogoDoors();
    void BreakLogoDoors(TitleParticles& particles, uint32_t& randomState);
    // 崩れ終わったか。
    bool IsCollapseFinished() const;

    // 板の真ん中と大きさ(カメラ・影の範囲を決める)。
    static Vector3 GetBoardCenter();
    static float GetBoardWidth();
    static float GetBoardHeight();

    // ③ の光が出る時刻(① の初めからの秒数)。
    float GetCompleteTime() const { return m_completeAt; }

private:
    enum class WallState
    {
        Waiting,    // まだ出ていない
        Dropping,   // 上から降りてくる(プレビューの見た目)
        Placed,     // 置いた
        Falling,    // 崩れて落ちている
        Gone,       // 雲の下へ消えた
    };

    struct Wall
    {
        GameObject* object = nullptr;
        BuildingPieceComponent* component = nullptr;
        GameObject* backing = nullptr;    // 穴の後ろの光る板(編集で開けると穴から光って見える)
        Vector3 target;                   // 置く位置
        std::array<bool, 9> openCells{};  // 編集で開けるマス(文字の所)
        std::array<int, 9> traceOrder{};  // なぞる順(開けるマスだけ。-1 は開けない)
        int openCount = 0;
        float order = 0.0f;               // 左から右への順(0〜1)
        float appearTime = 0.0f;          // 置かれる時刻
        float editStartTime = 0.0f;       // 編集を始める時刻
        WallState state = WallState::Waiting;
        int selectedCount = 0;            // なぞって選んだマスの数
        bool edited = false;
        bool sparked = false;             // ③ で光った
        // 崩れる時の動き。
        float fallTime = 0.0f;
        Vector3 position;
        Vector3 velocity;
        Vector3 rotation;
        Vector3 angularVelocity;
    };

    void PlaySeThrottled(int kind);

    std::vector<Wall> m_walls;
    float m_time = 0.0f;
    bool m_completeFired = false;
    bool m_collapsing = false;
    float m_collapseTime = 0.0f;
    float m_completeAt = 8.0f;   // ③ の時刻(Init で編集の終わりから決める)
    // 同じ音が重なりすぎないよう、最後に鳴らした時刻(建築・編集)。
    float m_lastBuildSe = -1.0f;
    float m_lastEditSe = -1.0f;
    // ③ の後に出すロゴ。ループの終わりはフェードで消す(2026-12-07 依頼者)。
    std::unique_ptr<CSprite> m_logo;
    bool m_logoShown = false;
    bool m_logoFading = false;
    float m_logoTime = 0.0f;
    float m_logoFadeTime = 0.0f;
    float m_doorBreakTime = -1.0f;   // O の真ん中の壁が崩れ始めてからの秒数(崩れていなければ負)
    // ロゴの O の真ん中(絵では透明にくり抜いてある)にはめる壁。0 = 下・1 = 上。ゲームと同じ正方形の 3×3 マス。
    struct LogoDoor
    {
        GameObject* object = nullptr;
        BuildingPieceComponent* component = nullptr;
        float centerPy = 0.0f;   // 絵の中の真ん中の高さ(px)
        bool falling = false;
        Vector3 position;
        Vector3 velocity;
        Vector3 rotation;
        Vector3 angularVelocity;
    };
    std::array<LogoDoor, 2> m_logoDoors{};
    // 絵の中の位置(px)を、今の弾みの倍率でワールドの位置にする(ロゴの面の上)。
    static Vector3 LogoPoint(float px, float py, float bounce);
    float LogoBounce() const;
    Vector3 DoorPosition(int index, float bounce) const;
};
