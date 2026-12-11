#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>
#include <cstdint>
#include <future>
#include <memory>
#include <string>
#include <unordered_map>

#include <vector>

#include "Component/Core/Component.h"
#include "system/BuildConfig.h"
#include "system/transform.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class CAnimationData;
class CAnimationMeshBlender;
class CAnimationObject;
class PlayerControllerComponent;
class PlayerGroundCollisionComponent;
class CAnimationClip;
class PlayerAnimationEditor;
class Box;
struct aiAnimation;

#pragma endregion

// 建築・編集の構え（GameScene が毎フレーム決める）。
enum class PlayerBuildPose : uint8_t
{
    None,   // 何も持たない
    Build,  // 建築モード（設計図と鉛筆で構える）
    Edit,   // 編集中（設計図を少し下げる）
};

// -----------------------------
//  Playerのアニメーション状態をまとめる。
// -----------------------------
#pragma region 状態定義

enum class PlayerAnimationState
{
    Idle,
    WalkStart,
    Walk,
    WalkStop,
    DashStart,
    Dash,
    DashFin,
    Jump,
    Climb,
    WalkBack,
    Count,
};

// -----------------------------
//  Debug表示用に状態名を文字列へ変換する。
// -----------------------------
const char* PlayerAnimationStateToString(PlayerAnimationState state);

#pragma endregion

// -----------------------------
//  PlayerAnimationComponentの初期設定をまとめる。
// -----------------------------
#pragma region 設定

struct PlayerAnimationSetupDesc
{
    // Animation素材がまだ無い時はfalseにすれば、状態管理だけを残して描画切り替えを止められる。
    bool enabled = true;

    // スキニング表示に使うPlayerモデル。未配置なら静的表示のまま動く。
    std::string modelFileName = "assets/model/player/ybot/YBot.fbx";
    std::string textureDirectory = "assets/model/player/ybot/";

    // Mixamoなどから取得したAnimation FBXの配置予定。
    std::string idleAnimationFileName = "assets/model/player/animation/mixamo/Anim_Idle.fbx";
    std::string walkStartAnimationFileName;
    // ふだんの移動(前・横)と後ろのクリップは「移動のアニメの組」(moveClipSet)で決める(2026-12-11 依頼者)。
    //  0 = Mixamo 小走り(初め) / 1 = Mixamo 歩き / 2 = UE の小走りを Y Bot に写した物(11/17〜12/10 の作り。比べる用。開発用のビルドだけ)。
    //  UE の素材は Unreal Engine の作品でしか使えないおそれがあるので、提出・企業へ送る物は Mixamo にする。
    //  組を変える時は ApplyMoveClipSet を通す(ファイル名と、足の運びを合わせる速さを一緒に変える)。
    int moveClipSet = 0;
    std::string walkAnimationFileName = "assets/model/player/animation/mixamo/Anim_Dash.fbx";
    std::string walkStopAnimationFileName = "assets/model/player/animation/mixamo/Anim_WalkStop.fbx";
    // DashStart は Dash の最初の部分を使う（Mixamo の Anim_DashStart はしゃがみ込むスタートダッシュで、参考動画と違うため。9/25 B案）。
    // ダッシュは歩幅の大きい走りにしたい(2026-12-04 依頼者。Fortnite のダッシュは歩きより歩幅が 1.3 倍で、足の速さは 1 割増しだけ。
    //  docs/第3回審査会/動画の読み取り_1203/Fortnite歩きとダッシュ_60fps.md)。Mixamo の素手の走り 20 本を測り、1歩が身長に一番近い
    //  Running(Running Leaning Back Or Forth。In Place・1周 20 コマで2歩・1歩 約 1.0 身長)にした(2026-12-04 依頼者「Running にする」)。
    //  Sprint / Two Cycle Sprint は 約 0.93 身長、前の小走りは 約 0.82 身長。クリップを変えたら dashClip* の値を測り直す。
    std::string dashStartAnimationFileName = "assets/model/player/animation/mixamo/Anim_Run_Lean.fbx";
    std::string dashAnimationFileName = "assets/model/player/animation/mixamo/Anim_Run_Lean.fbx";
    std::string jumpAnimationFileName = "assets/model/player/animation/mixamo/Anim_Jump.fbx";
    std::string climbAnimationFileName = "assets/model/player/animation/mixamo/Anim_Climb.fbx";
    std::string walkBackAnimationFileName = "assets/model/player/animation/mixamo/Anim_WalkBack.fbx";

    // 足の運びを、実際に動いた速さに合わせる（足が床を滑る・回るのに進まない、を無くす。2026-11-17）。
    //  再生の速さ = 実際の水平の速さ ÷ クリップが1倍で進む速さ。クリップが1倍で進む速さ = 下の値 × キャラの見た目の倍率(PRS の Scale)。
    //  値はゲームの中で測って決めた（2026-11-23。台本の FOOT_TRACK で、着いている足が地面の上で動いた分が 0 に近くなる値）。
    //  前の値（retarget_loop.py の「腰の高さの何倍進むか」× 1.093 = 前 7.03・後ろ 7.35）は大きすぎ、足の運びが遅くて
    //  着いた足が進む向きへ 約30%（後ろ 約17%）滑っていた。
    bool matchPlaybackToMoveSpeed = true;
    //  初めの値は Mixamo 小走りの組(ApplyMoveClipSet の表の 0 番と同じ)。2026-12-11 に測った値:
    //  Mixamo 小走り(Anim_Dash) 5.0・Mixamo 歩き(Anim_Walk) 1.7・Mixamo 後ろ歩き(Anim_WalkBack) 1.3・UE 前 5.0・UE 後ろ 5.7。
    float forwardClipSpeedPerScale = 5.0f;    // Mixamo 小走り（キャラの倍率 30 で 約 150/秒）
    float backClipSpeedPerScale = 1.3f;       // Mixamo 後ろ歩き（約 39/秒。歩きなので遅い）
    // 前の小走り(Jog_Fwd)で足が着くコマ: 最初の着地のコマと、1歩のコマ数(36 コマで4歩。8・17・26・35 コマ目に着く)。
    float forwardClipFirstContactFrame = 8.0f;
    float forwardClipStepFrames = 9.0f;
    // ダッシュのクリップ(Anim_Run_Lean)の、1倍で進む速さ・最初に足が着くコマ・1歩のコマ数。
    //  速さ: Mixamo の元の速さ 568cm/秒 を小走り(5.0 = 約 150/秒・元 約 500cm/秒)と同じ割合でゲームへ直した値(約 171/秒)。
    //  コマ: 1周 19 コマ(20 コマ目は 0 コマ目と同じ)で2歩・ゲームの中で足の高さを測ると 約 7 コマ目と 16.5 コマ目に着く(2026-12-04)。
    float dashClipSpeedPerScale = 5.7f;
    float dashClipFirstContactFrame = 7.0f;
    float dashClipStepFrames = 9.5f;
    // ダッシュの指を歩きの指の曲がりにそろえる(Running は指が伸びたまま。2026-12-04 依頼者)
    bool dashFingersFromWalk = true;
    float matchedPlaybackMin = 0.35f;         // 止まりかけでも足が止まって見えないように
    float matchedPlaybackMax = 3.0f;
    // 前のめり（度。背骨3本へ等分して足す）と、腕の振りの大きさ（1 = クリップのまま・0 = 振らない）。ふだん・走り・後ろで別。
    // 腕の振りは 肩（上腕）と 肘（前腕）で別（2026-11-23 依頼者。後ろ歩きで肩から大きく振ると変に見えるため）。
    float walkLeanDegrees = 4.0f;
    float dashLeanDegrees = 14.0f;
    float backLeanDegrees = 0.0f;
    float walkArmSwingScale = 0.8f;     // 肩
    float dashArmSwingScale = 1.4f;
    float backArmSwingScale = 0.3f;
    float walkElbowSwingScale = 0.8f;   // 肘
    float dashElbowSwingScale = 1.4f;
    float backElbowSwingScale = 1.0f;
    // 移動のアニメの組ごとの「クリップの直し」(2026-12-11 依頼者「元のクリップ(UE 小走り)に寄せて」)。
    //  前のクリップの前のめりに足す値(上の前のめりと同じ単位)と、肩の振りに掛ける倍率。
    //  Mixamo 小走りはもとが速い走りで、体が UE 小走りより 約 11° 前に傾き(首の所で)・肩の振りが少し大きいので、ここで UE の見た目にそろえる。
    //  こうしておくと、上の前のめり・振りの値は、どの組でも「UE 小走りと同じ見た目の値」になる。ApplyMoveClipSet が入れる。
    float walkClipLeanOffset = -20.0f;
    float walkClipSwingScale = 0.9f;

    // 横・後ろへ動く時（9/26 依頼者指定。参考: Fortnite の動画）。上半身はほぼ正面（カメラの向き）のまま。
    //  この角度（度）より後ろへ動く時は後ろ歩きのクリップ（WalkBack）。
    float walkBackAngleDegrees = 112.5f;
    //  横・斜めへ動く時は、腰から下を進む向きへひねり、上半身をその分だけ正面へ戻す。
    //  ひねる角度の上限（度）/ 上半身を戻す割合 / ひねりが追いつく速さ（大きいほど速い）。
    float strafeHipYawMaxDegrees = 70.0f;
    float strafeTorsoCounterRatio = 0.6f;
    float strafeTwistResponse = 12.0f;
    //  横歩きの上半身（9/26 依頼者指定。参考動画 4.8〜5.5秒）:
    //   進む向きへ体を傾ける角度（度）/ 一歩ごとに肩を左右に揺らす角度（度）/ 腕の前後の振りを抑える割合（0〜1。0＝前後に歩く時と同じに振る。9/26 依頼者指定で 0）。
    float strafeLeanDegrees = 7.0f;
    float strafeSwayDegrees = 4.0f;
    float strafeArmSwingDamping = 0.0f;
    //   腕を肘を曲げて体の前に構える自作クリップ（Additive。横歩きの間だけ効かせる。Animation Editor で調整できる）。
    std::string strafeUpperClipName = "StrafeUpper";

    // 自作アニメーション（キーフレーム）の置き場所。*.clip.txt を起動時に全部読む。
    std::string customClipDirectory = "assets/animation/custom/";

    // 既存Animation処理はフレーム番号で進めるため、秒からフレームへ変換する基準値。
    float animationFrameRate = 30.0f;

    // 見た目上、Dashだけ少し速く再生したい時の倍率。
    float dashPlaybackSpeed = 1.15f;

    // Short playback windows for Dash start and finish.
    float dashStartDurationSeconds = 0.22f;
    float dashFinDurationSeconds = 0.16f;

    // 歩き⇔ダッシュの切り替えにかける時間（秒）。参考動画: 始まりは約0.2秒で前傾と腕振りへ、終わりは約0.15秒で上体が起きる。
    float dashStartBlendSeconds = 0.20f;
    float dashStopBlendSeconds = 0.18f;

    // ダッシュの始まり / 終わりに1回だけ重ねる自作クリップ（前傾を一瞬強める / 上体が起きて落ち着く）。
    std::string dashStartClipName = "DashStart";
    std::string dashStopClipName = "DashStop";

    // 歩き⇔ダッシュの切り替えで、足の運び（どちらの足が前か）を揃えて始める。
    bool syncLocomotionPhase = true;

    // Mixamo FBXを直接Animated Meshとして使う時の大きさ補正。
    float modelScaleMultiplier = 0.01f;

    // モデルの色を上書きする（Y Bot の青緑を UE のマネキン風の銀灰色にする）。
    // 明るいマテリアルを体、暗いマテリアルを関節として塗り分ける。
    bool overrideModelColors = true;
    std::array<float, 3> bodyColor = { 0.72f, 0.73f, 0.76f };
    std::array<float, 3> jointColor = { 0.16f, 0.16f, 0.18f };

    // 別の体型のキャラで作られたAnimationを、モデル自身の骨の長さに合わせる（回転だけ使う）。
    // false にすると Animation に入っている骨の長さのまま再生する（体型が違うと関節が離れる）。
    bool retargetClipsToModel = true;

    // WalkStart uses the first part of Walk when a dedicated file is not set.
    float walkStartDurationSeconds = 0.20f;

    // Keep WalkStop short enough to avoid replaying spare end frames.
    float walkStopDurationSeconds = 0.55f;

    // Cross-fade time between animation states.
    float transitionBlendSeconds = 0.14f;

    // Animation長が取得できない時に使う1回再生系の仮時間。
    float jumpFallbackDurationSeconds = 0.8f;

    // Skip the crouch anticipation frames at the start of Mixamo Jump.
    float jumpStartFrame = 8.0f;
    float climbFallbackDurationSeconds = 1.0f;

    // 着地直後に即Locomotionへ戻りすぎないための最小滞在時間。
    float jumpReturnDelaySeconds = 0.12f;

    // true: Mixamo のジャンプの代わりに「待機の上半身 ＋ 自作キーフレーム」で空中の姿勢を作る（9/24 依頼者指定）。
    //  JumpAir: 空中の足の曲げ伸ばし。時間ではなく空中の状態(0=踏み切り / 0.5=頂点 / 1=着地の直前)で進める。
    //  JumpLand: 着地した瞬間に1回だけ重ねる軽い沈み込み。
    bool keyframeJump = true;
    std::string jumpAirClipName = "JumpAir";
    std::string jumpLandClipName = "JumpLand";
    // 空中の姿勢を効かせ始める / やめる時の速さ（秒）。
    float jumpAirFadeInSeconds = 0.05f;
    float jumpAirFadeOutSeconds = 0.10f;

    // 建築・編集の構え（9/30。参考: docs/Fortnite_プレイヤー視点分析書.md §12.4）。
    //  建築モードの間は左手に設計図・右手に鉛筆を持って構える（Hold: 走っても腕の構えを崩さない）。
    //  ダッシュ中・よじ登り中は持ち物をしまい、終わると設計図が腰の低い所から戻る。
    std::string buildStanceClipName = "BuildStance";
    std::string editStanceClipName = "EditStance";
    std::string buildEquipClipName = "BuildEquip";     // 建築モードに入った瞬間（設計図を掲げてから構える）
    std::string buildReturnClipName = "BuildReturn";   // ダッシュ等をやめて構えに戻る時
    // 持ち物（設計図・鉛筆）を手に描く。大きさ・置き方は tools/anim_retarget/build_poses.py の PROPS と同じ。
    bool drawBuildProps = true;

    // ジャンプせずに足場から落ちた時も空中の姿勢にする（歩きのまま落ちて空中を歩いて見えないように）。
    //  この秒数より長く足が地面から離れて下へ動いている時だけ（階段を下りる時の一瞬の浮きでは切り替えない）。
    float ledgeFallDelaySeconds = 0.10f;
    //  落ちている間の空中の姿勢（JumpAir の進み具合。0.5=頂点でいちばん膝を曲げる / 1=伸びきる）。
    //  9/26 依頼者指定: 段から落ちる時は脚をまっすぐ寄りに（0.65 → 0.9）。ジャンプの形は変えない。
    float ledgeFallAirPhase = 0.9f;
};

#pragma endregion

class PlayerAnimationComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerAnimationComponent();
    explicit PlayerAnimationComponent(PlayerAnimationSetupDesc setup);

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~PlayerAnimationComponent() override;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // -----------------------------
    //  Animation素材の配置情報を設定する。
    // -----------------------------
    void SetAnimationSetup(const PlayerAnimationSetupDesc& setup);

    // -----------------------------
    //  操作状態を取得するControllerを設定する。
    // -----------------------------
    void SetController(PlayerControllerComponent* controllerComponent);

    // -----------------------------
    //  接地状態を取得するGroundCollisionを設定する。
    // -----------------------------
    void SetGroundCollision(PlayerGroundCollisionComponent* groundCollisionComponent);

    // -----------------------------
    //  PlayerのAnimation状態を切り替える。
    // -----------------------------
    void ChangeState(PlayerAnimationState nextState);

    // -----------------------------
    //  操作の部品(Controller)が無い時に流す状態を決める(タイトル画面でキャラを走らせる。2026-12-07)。
    //  Controller がある時は使わない(ふだんのゲームは今までどおり入力から決める)。
    // -----------------------------
    void SetScriptedState(PlayerAnimationState state) { m_scriptedState = state; }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在のAnimation状態を取得する。
    // -----------------------------
    PlayerAnimationState GetCurrentState() const { return m_currentState; }

    // -----------------------------
    //  現在のAnimation状態名を取得する。
    // -----------------------------
    const char* GetCurrentStateName() const;

    // -----------------------------
    //  Animation素材を読み込んで描画できる状態か確認する。
    // -----------------------------
    bool IsAnimationReady() const { return m_animationReady; }

    // -----------------------------
    //  読み込み済みClip数を取得する。
    // -----------------------------
    int GetLoadedClipCount() const { return m_loadedClipCount; }

    // -----------------------------
    //  Skinningに使える頂点数を取得する。
    // -----------------------------
    int GetSkinnedVertexCount() const { return m_skinnedVertexCount; }

    // -----------------------------
    //  指定状態のClipが読み込まれているか確認する。
    // -----------------------------
    bool HasClip(PlayerAnimationState state) const;

    // -----------------------------
    //  現在の状態になってからの経過秒。遠隔検証(GET ANIM)で使う。
    // -----------------------------
    float GetStateElapsedSeconds() const { return m_stateElapsedSeconds; }

    // -----------------------------
    //  遷移のブレンド率(0=切り替えた直後、1=混ぜ終わり)。遠隔検証(GET ANIM)で使う。
    // -----------------------------
    float GetBlendRate() const
    {
        if (m_blendDurationSeconds <= 0.0f) {
            return 1.0f;
        }
        const float rate = m_blendElapsedSeconds / m_blendDurationSeconds;
        return (rate < 0.0f) ? 0.0f : ((rate > 1.0f) ? 1.0f : rate);
    }

    // -----------------------------
    //  切り替えで混ぜている2本のクリップの、太ももの向きの近さ(1=同じ / 下がるほど足が食い違う)。
    //  混ぜていない時は -1。遠隔検証(LOG ANIM)と台本(ASSERT_LEG_MATCH_MIN)で使う。
    // -----------------------------
    float GetLegBlendMatch() const;

    // 歩き⇔ダッシュで足の運びを揃えるか（比較の検証用に切り替えられる）。
    void SetLocomotionPhaseSync(bool enabled) { m_setup.syncLocomotionPhase = enabled; }
    bool IsLocomotionPhaseSync() const { return m_setup.syncLocomotionPhase; }

    // 歩き⇔ダッシュを混ぜている間の GetLegBlendMatch の最小値（記録が無い時は 2）と、その記録の消去。
    float GetMinWalkDashLegMatch() const { return m_minWalkDashLegMatch; }

    // 横・斜めへ動く時に腰から下をひねっている角度（度。+ で右へ）。遠隔検証(GET ANIM)と台本で使う。
    float GetStrafeYawDegrees() const { return m_strafeYaw * 57.2957795f; }

    // 歩き・走りの見た目の値（前のめり・腕の振り・足の運びを速さに合わせるか）を、ゲームの窓から変える（2026-11-17）。
    PlayerAnimationSetupDesc& GetLocomotionSetup() { return m_setup; }
    // 今の再生の速さ（足の運びを速さに合わせている時はその値）と、実際の水平の速さ。台本と窓で使う。
    float GetCurrentPlaybackSpeed() const;
    float GetActualHorizontalSpeed() const { return m_actualHorizontalSpeed; }
    // 走りのクリップの1歩の中の位置(0 = 足が着いた瞬間 → 1 = 次に着く直前)。走りでない・クリップが無い時は負の値。
    // ダッシュ中のカメラの揺れを足の着地に合わせるのに使う(2026-11-17)。
    float GetDashStepPhase() const;
    // 今のクリップのコマ(台本の FOOT_TRACK で、足が着くコマを測るのに使う)。
    float GetCurrentClipFrame() const;
    // ボーンのモデル空間の行列(最後のアニメの更新の後)。台本の ASSERT_POSE_STILL で、ポーズが毎フレーム変わるかを見るのに使う。
    bool GetBoneModelMatrix(const std::string& boneName, Matrix4x4& outMatrix) const;
    bool GetBoneWorldPosition(const std::string& boneName, Vector3& outPosition) const;
    // アニメのキーの間を補間するか(初めは true。false = 近いキーのポーズに飛ぶ前の動き。台本の ANIM_INTERP で比べる用)。
    static void SetKeyInterpolation(bool enabled);
    // ダッシュ中でも壁に押し付けて進んでいない(歩きの姿勢にしている)か(11/09 の決まり)。
    bool IsDashBlockedByWall() const { return m_dashBlockedByWall; }
    // 検証用: 腰のひねりを指定の角度（度）に固定する / 解除する（止まったまま向きを確かめるため）。
    void SetStrafeYawOverride(bool enabled, float degrees)
    {
        m_strafeYawOverride = enabled;
        m_strafeYawOverrideDegrees = degrees;
    }
    void ResetMinWalkDashLegMatch() { m_minWalkDashLegMatch = 2.0f; }

    // -----------------------------
    //  モデルの描画だけを止める(アニメーションの更新は続ける)。リスポーン直後の点滅用。
    // -----------------------------
    void SetModelHidden(bool hidden) { m_modelHidden = hidden; }
    bool IsModelHidden() const { return m_modelHidden; }

    // -----------------------------
    //  やられた時の演出用。モデルを描く位置と向き(Yaw)だけを差し替える(GameObject の位置・当たり判定は動かさない)。
    //  アニメーションも止めて、その時の姿勢のまま動かす。
    // -----------------------------
    void SetDrawOverride(bool enabled, const Vector3& position = Vector3(0.0f, 0.0f, 0.0f), float yaw = 0.0f)
    {
        m_drawOverride = enabled;
        m_drawOverridePosition = position;
        m_drawOverrideYaw = yaw;
    }
    bool HasDrawOverride() const { return m_drawOverride; }

    // キャラ本体の影を落とす。
    bool CastsShadow() const override { return true; }

    // ステージを出る時に取っておいたモデルとクリップを捨てる（アプリの終了時、描画の後片付けの前に呼ぶ）。
    static void ReleaseSharedResources();
    // 起動の最初に、キャラのモデルのファイルを別のスレッドで読み始める(2026-12-05 依頼者「ロードを早く」)。
    // 初めてステージを組み立てる時に受け取る(まだなら待つ)。読むのはファイルだけで、DirectX への登録はメインのスレッド。
    static void PrefetchSharedResources();

    // 移動のアニメの組(前・横と後ろのクリップ・足の運びを合わせる速さ。2026-12-11)。
    //  組の数・名前・使えるか(UE の組は開発用のビルドだけ)。ApplyMoveClipSet は使えない組を 0 にする。
    static int GetMoveClipSetCount();
    static const char* GetMoveClipSetName(int set);
    static bool IsMoveClipSetAvailable(int set);
    static void ApplyMoveClipSet(PlayerAnimationSetupDesc& setup, int set);
    // 組を変える(変わったら読み直す)。
    void SetMoveClipSet(int set);

    // -----------------------------
    //  自作アニメーション（キーフレーム）を Mixamo の動きの上に重ねて1回再生する。
    //  clipName は *.clip.txt の CLIP name。見つからなければ false。
    // -----------------------------
    bool PlayOverlayClip(const std::string& clipName);

    // 自作クリップの「腰」（上半身の前後の傾き）。実際の骨ではなく、角度を背骨3本(Spine/Spine1/Spine2)へ等分して足す。
    static constexpr const char* kWaistJointName = "Waist";
    void StopOverlayClip();
    // 再生を始めた直後はフェードインで重みが 0 なので、再生中フラグも見る
    bool IsOverlayPlaying() const { return m_overlay.clip != nullptr && (m_overlay.playing || m_overlay.weight > 0.0f); }
    std::string GetOverlayClipName() const;
    float GetOverlayWeight() const { return m_overlay.weight; }
    float GetOverlayTime() const { return m_overlay.time; }
    int GetCustomClipCount() const { return static_cast<int>(m_customClips.size()); }

    // 建築・編集の構え。建築モードに入った瞬間は持ち替えの動き（BuildEquip）を1回重ねる。
    void SetBuildPose(PlayerBuildPose pose);
    PlayerBuildPose GetBuildPose() const { return m_buildLayer.pose; }
    float GetBuildStanceWeight() const { return m_buildLayer.buildWeight; }
    float GetEditStanceWeight() const { return m_buildLayer.editWeight; }
    // 持ち物（設計図・鉛筆）を描いているか（ダッシュ中・よじ登り中はしまう）
    bool AreBuildPropsVisible() const { return m_buildLayer.pose != PlayerBuildPose::None && !m_buildLayer.suppressed; }

    // ジャンプの空中の姿勢（0=踏み切り / 0.5=頂点 / 1=着地の直前）と効き具合。遠隔検証(GET ANIM)で使う。
    float GetAirPhase() const { return m_airLayer.phase; }
    float GetAirWeight() const { return m_airLayer.weight; }

#if GAME_ENABLE_DEBUG_UI
    // -----------------------------
    //  自作アニメーションの編集ウィンドウ（Debug/Develop 限定。PlayerAnimationEditor.cpp）。
    // -----------------------------
    //  inStageEditor: ステージエディタの時に true（窓を最前面に出す）。
    //  refreshPoseWhileFrozen: ステージエディタの停止中など OnUpdate が止まっている時に true。
    void DrawAnimationEditorWindow(bool inStageEditor = false, bool refreshPoseWhileFrozen = false);

    // 編集ウィンドウを開いて、クリップと再生ヘッドを選ぶ（AI 検証の台本 ANIM_EDITOR_OPEN 用）。
    void OpenAnimationEditor(const std::string& clipName, float time, bool openBodyPartCombo = false);

    // AI 検証用: 編集ウィンドウの取り消し / やり直しを確かめる（台本 SELFTEST_ANIM_UNDO）。失敗した時は理由を返す。
    std::string RunAnimationEditorUndoSelfTest();

    // AI 検証用: コマのコピー / 切り取り / 貼り付け / 削除と「腰」を確かめる（台本 SELFTEST_ANIM_FRAMEOPS）。
    std::string RunAnimationEditorFrameOpsSelfTest();

    // AI 検証用: 編集ウィンドウのコマの操作(copy / cut / paste / delete)を頼む・骨を選ぶ（台本 ANIM_EDITOR_FRAMEOP / ANIM_EDITOR_BONE）。
    void RequestAnimationEditorFrameAction(const std::string& action, float time);
    void SelectAnimationEditorBone(const std::string& boneName);
#endif

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

#pragma endregion

private:

// -----------------------------
//  内部で使用する型をまとめる。
// -----------------------------
#pragma region 内部型

    struct AnimationClip
    {
        std::string name;
        std::string fileName;
        bool loop = true;
        float playbackSpeed = 1.0f;
        float fallbackDurationSeconds = 0.0f;
        float durationSeconds = 0.0f;
        float maxDurationSeconds = 0.0f;
        aiAnimation* animation = nullptr;
    };

#pragma endregion

// -----------------------------
//  初期化処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

    // -----------------------------
    //  Player用のスキニングShaderを準備する。
    // -----------------------------
    void EnsureSkinningShader();

    // -----------------------------
    //  Animation用モデルとClipを読み込む。
    // -----------------------------
    bool LoadAnimationResources();

    // -----------------------------
    //  設定値からClip配列を作る。
    // -----------------------------
    void BuildClipSettings();

    // -----------------------------
    //  1つのAnimation Clipを読み込む。
    // -----------------------------
    bool LoadClip(PlayerAnimationState state);

    bool ApplyLoadedClip(
        PlayerAnimationState state,
        std::unique_ptr<CAnimationData> clipAnimationData);

    bool ShareWalkStartFromWalkClip();

    bool ShareDashFinFromIdleClip();

    bool ShareDashStartFromDashClip();
    void MatchDashFingersToWalk();

    // 歩き⇔ダッシュの切り替えで、次のクリップを始めるフレーム（足の運びを前のクリップに揃える）。
    float CalculatePhaseSyncedStartFrame(const AnimationClip& previousClip, float previousFrame,
        const AnimationClip& nextClip) const;

    // ダッシュの始まり / 終わりに合わせて自作クリップを重ねる。
    void PlayDashTransitionOverlay(PlayerAnimationState previousState);

    // 横・斜めへ動く時の腰のひねりを、動く向きへ追いつかせる。
    void UpdateStrafeTwist(float deltaSeconds);

    // 腰から下を m_strafeYaw だけひねり、上半身を正面へ戻す（CAnimationMesh から呼ばれる）。
    void ApplyStrafeTwist(std::unordered_map<std::string, SRTQ>& localPose) const;

    // ふだんの移動・走りの前のめりと腕の振りの効き具合を、今の状態へ追いつかせる（2026-11-17）。
    void UpdateLocomotionStyle(float deltaSeconds);
    // 前のめり（背骨3本）と腕の振りの大きさを、今の姿勢に足す（ApplyOverlayToPose から呼ぶ）。
    void ApplyLocomotionStyle(std::unordered_map<std::string, SRTQ>& localPose) const;
    // 足の運びを動く速さに合わせた再生の速さ（合わせない状態・設定がオフの時は負の値）。
    float CalculateMatchedPlaybackSpeed(PlayerAnimationState state) const;

    void ResetDeferredClipLoading();

    void StartNextDeferredClipLoad();

    void UpdateDeferredClipLoading();

    bool ShouldLoadClipDeferred(PlayerAnimationState state) const;

    // -----------------------------
    //  モデルにSkinning用のWeightが入っているか確認する。
    // -----------------------------
    bool ValidateSkinWeights();

    // Setup の色でモデルのマテリアル色を上書きする。
    void ApplyModelColorOverride();

    // モデル自身の骨の長さ（ボーンごとの初期位置）を集める。
    void CollectModelBoneTranslations();

    // 自作アニメーションのフォルダから *.clip.txt を全部読む。
    void LoadCustomClips();

    // 重ね再生の時間と重みを進める。
    void UpdateOverlay(float deltaSeconds);

    // 重ね再生中の自作クリップで、ボーンのローカル姿勢を書き換える（CAnimationMesh から呼ばれる）。
    void ApplyOverlayToPose(std::unordered_map<std::string, SRTQ>& localPose) const;

    // 自作クリップ1本を、指定の時刻・効き具合でローカル姿勢に重ねる。
    void ApplyClipLayer(std::unordered_map<std::string, SRTQ>& localPose,
        const CAnimationClip& clip, float time, float weight) const;

    // 名前で自作クリップを探す（無ければ nullptr）。
    CAnimationClip* FindCustomClip(const std::string& clipName) const;

    // ジャンプの空中の姿勢（JumpAir）の進み具合と効き具合を、空中の状態から決める。
    void UpdateAirLayer(float deltaSeconds);

    // 建築・編集の構えの重みを進める（ダッシュ中はしまい、やめたら戻す）。
    void UpdateBuildLayer(float deltaSeconds);
    // 待機の1コマ目の骨の回転（無ければ nullptr）。
    const Quaternion* FindIdleKeyRotation(const std::string& boneName) const;
    // 設計図・鉛筆を手に描く（OnDraw でモデルの後に）。
    void DrawBuildProps(const Matrix4x4& worldMatrix);

    // ジャンプ（keyframeJump）で、待機のクリップを空中の土台として共有する。
    bool ShareJumpFromIdleClip();

    // -----------------------------
    //  初期化後に設定が入った時、Animationリソースを読み直す。
    // -----------------------------
    void ReloadAnimationResources();

    // 読み込んだモデルとクリップを次のステージのために取っておく / 取っておいた物を使う（ロード時間の短縮）。
    std::string MakeSharedResourceSignature() const;
    void StashSharedResources();
    bool TryRestoreSharedResources();

#pragma endregion

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

    // -----------------------------
    //  現在の入力と接地状態から次の状態を決める。
    // -----------------------------
    PlayerAnimationState ResolveNextState() const;

    // -----------------------------
    //  Idle / Walk / Dashのどれへ戻すか決める。
    // -----------------------------
    PlayerAnimationState ResolveLocomotionState() const;

    // -----------------------------
    //  1回再生系Animationが終了したか確認する。
    // -----------------------------
    bool IsOneShotFinished(PlayerAnimationState state) const;

    // -----------------------------
    //  指定状態が再生できない時の代替状態を決める。
    // -----------------------------
    PlayerAnimationState SelectPlayableState(PlayerAnimationState preferredState) const;

    bool CanEnterStateBeforeClipReady(PlayerAnimationState state) const;

    float GetAnimationStartFrame(PlayerAnimationState state) const;

    PlayerAnimationState SelectDashStartState() const;

    PlayerAnimationState SelectDashFinState() const;

    // -----------------------------
    //  秒から既存Animation更新用のフレーム進行量へ変換する。
    // -----------------------------
    float CalculateFrameStep(uint64_t deltatime) const;

    float CalculateDeltaSeconds(uint64_t deltatime) const;

    void UpdateAnimationObject(uint64_t deltatime, float deltaSeconds);

    PlayerAnimationState SelectWalkStartState() const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    PlayerAnimationSetupDesc m_setup;

    std::array<AnimationClip, static_cast<std::size_t>(PlayerAnimationState::Count)> m_clips;

    std::array<std::unique_ptr<CAnimationData>, static_cast<std::size_t>(PlayerAnimationState::Count)> m_animationData;
    std::future<std::unique_ptr<CAnimationData>> m_deferredClipLoadFuture;
    std::unique_ptr<CAnimationMeshBlender> m_animationMesh;
    std::unique_ptr<CAnimationObject> m_animationObject;

    PlayerControllerComponent* m_controllerComponent = nullptr;
    PlayerGroundCollisionComponent* m_groundCollisionComponent = nullptr;

    PlayerAnimationState m_currentState = PlayerAnimationState::Idle;
    float m_stateElapsedSeconds = 0.0f;
    aiAnimation* m_blendFromAnimation = nullptr;
    float m_blendFromFrame = 0.0f;
    float m_blendFromPlaybackSpeed = 1.0f;
    float m_blendElapsedSeconds = 0.0f;
    float m_blendDurationSeconds = 0.0f;
    bool m_blendFromLoop = true;
    PlayerAnimationState m_blendFromState = PlayerAnimationState::Idle;

    // 歩き⇔ダッシュを混ぜている間の、太ももの向きの近さの最小値（検証用。記録が無い時は 2）。
    float m_minWalkDashLegMatch = 2.0f;
    bool m_isBlending = false;
    int m_loadedClipCount = 0;
    int m_skinnedVertexCount = 0;

    // モデルのボーン名 → 初期位置。Clip の骨の長さをモデルに合わせる時に使う。
    std::unordered_map<std::string, std::array<float, 3>> m_modelBoneTranslations;
    bool m_animationReady = false;
    bool m_modelHidden = false;
    // やられた時の演出で、描く位置と向きを差し替えている間(アニメーションも止める)。
    bool m_drawOverride = false;
    // Controller が無い時に流す状態(SetScriptedState)。
    PlayerAnimationState m_scriptedState = PlayerAnimationState::Idle;
    Vector3 m_drawOverridePosition = Vector3(0.0f, 0.0f, 0.0f);
    float m_drawOverrideYaw = 0.0f;
    bool m_skinShaderReady = false;
    bool m_deferredClipLoadingComplete = true;
    PlayerAnimationState m_deferredClipLoadState = PlayerAnimationState::Count;
    std::size_t m_nextDeferredClipLoadIndex = 0;

    // モデルのボーン名 → 初期回転(x,y,z,w)。Override の自作クリップの基準に使う。
    std::unordered_map<std::string, std::array<float, 4>> m_modelBoneRotations;

    // モデルのボーン名（親→子の順）。エディタの骨の一覧に使う。
    std::vector<std::string> m_modelBoneNames;

    // 自作アニメーション（キーフレーム）。Mixamo の動きの上に重ねて再生する。
    std::vector<std::unique_ptr<CAnimationClip>> m_customClips;

    struct OverlayState
    {
        CAnimationClip* clip = nullptr;
        float time = 0.0f;       // 秒
        float weight = 0.0f;     // 0=効かない / 1=全部効く
        bool playing = false;    // true の間だけ時間が進む
        bool fadingOut = false;
        bool manual = false;     // エディタのプレビュー中（時間と重みをエディタが決める）
    };
    OverlayState m_overlay;

    // ジャンプの空中の姿勢（JumpAir）。時刻は時間ではなく空中の状態で決める。
    struct AirLayerState
    {
        CAnimationClip* clip = nullptr;
        float phase = 0.0f;      // 0=踏み切り / 0.5=頂点 / 1=着地の直前
        float weight = 0.0f;
        float takeoffY = 0.0f;   // 踏み切った高さ（同じ高さへ着地する前提で、着地までの残り時間を見積もる）
        bool fromLedge = false;  // ジャンプせずに足場から落ちた（着地の高さが分からないので姿勢を固定する）
    };
    AirLayerState m_airLayer;

    // 建築・編集の構え（BuildStance / EditStance を効かせる重み）
    struct BuildLayerState
    {
        PlayerBuildPose pose = PlayerBuildPose::None;
        float buildWeight = 0.0f;
        float editWeight = 0.0f;
        bool suppressed = false;   // ダッシュ中・よじ登り中（持ち物をしまう）
    };
    BuildLayerState m_buildLayer;
    std::unique_ptr<Box> m_propBox;

    // 待機(Idle)の1コマ目の骨の回転。Hold のクリップの腕の土台にする（初めて使う時に作る）。
    mutable std::unordered_map<std::string, Quaternion> m_idleKeyRotations;

    // 足が地面から離れて下へ動き続けている秒数（足場から落ちたかの判定用）。
    float m_ungroundedFallSeconds = 0.0f;

    // 実際に水平に動いた速さ（前のフレームとの位置の差。少しならす）。ダッシュ中でも壁に押し付けて
    // ほとんど進んでいない間は、前かがみのダッシュの姿勢をやめて歩きにする（頭が壁にめり込むため。2026-11-09）。
    struct SpeedSample
    {
        float time = 0.0f;
        Vector3 position = Vector3(0.0f, 0.0f, 0.0f);
    };
    static constexpr int kSpeedSampleCount = 64;   // 最近の位置の記録(約0.25秒分あれば足りる)
    SpeedSample m_speedSamples[kSpeedSampleCount]{};
    int m_speedSampleHead = 0;
    int m_speedSampleCount = 0;
    float m_speedSampleClock = 0.0f;
    float m_actualHorizontalSpeed = 0.0f;
    // ふだんの移動・走りの見た目の効き具合（0〜1。UpdateLocomotionStyle で追いつかせる）と、腕の振りのならした平均。
    float m_locomotionWalkWeight = 0.0f;
    float m_locomotionDashWeight = 0.0f;
    float m_locomotionBackWeight = 0.0f;
    float m_locomotionDeltaSeconds = 0.0f;
    // 腕の振りの平均の姿勢。前のクリップ(歩き・走り)と後ろのクリップで別に持ち、消さずに使い続ける(2026-11-23)。
    struct ArmAverage
    {
        Quaternion pose;
        float seconds = 0.0f;   // ならした秒数(初めは全部の平均・上限からは長い移動平均)
    };
    mutable std::unordered_map<std::string, ArmAverage> m_locomotionArmAverage;
    bool m_dashBlockedByWall = false;
    float m_dashHeldSeconds = 0.0f;   // ダッシュを続けている秒数(始めてすぐは止まっているか見ない)

    // 横・斜めへ動く時に腰から下をひねっている角度（ラジアン。+ で右へ）。
    float m_strafeYaw = 0.0f;
    // 横歩きの足の運びの位置（0〜1。一歩ごとの肩の揺れに使う）と、腕の振りを抑えるための平均の姿勢。
    float m_strafeStepPhase = 0.0f;
    float m_strafeDeltaSeconds = 0.0f;
    mutable std::unordered_map<std::string, Quaternion> m_strafeArmAverage;
    bool m_strafeYawOverride = false;
    float m_strafeYawOverrideDegrees = 0.0f;

#if GAME_ENABLE_DEBUG_UI
    std::unique_ptr<PlayerAnimationEditor> m_editor;
#endif

    friend class PlayerAnimationEditor;

#pragma endregion
};

