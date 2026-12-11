// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerAnimationComponent.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
#include <unordered_map>
#include <utility>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include "Component/Player/PlayerAnimationEditor.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"
#include "system/CAnimationClip.h"
#include "system/CAnimationClipIO.h"
#include "system/CAnimationData.h"
#include "system/CAnimationMeshBlender.h"
#include "system/CAnimationObject.h"
#include "system/CShader.h"
#include "system/meshmanager.h"
#include "system/renderer.h"

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
constexpr const char* kSkinShaderName = "PlayerSkinShader";
constexpr std::array<PlayerAnimationState, 9> kDeferredClipLoadOrder = {
    PlayerAnimationState::Idle,
    PlayerAnimationState::Walk,
    PlayerAnimationState::WalkStart,
    PlayerAnimationState::WalkStop,
    PlayerAnimationState::DashStart,
    PlayerAnimationState::Dash,
    PlayerAnimationState::WalkBack,
    PlayerAnimationState::Jump,
    PlayerAnimationState::Climb,
};

// -----------------------------
//  enumを配列Indexへ変換する。
// -----------------------------
std::size_t ToClipIndex(PlayerAnimationState state)
{
    return static_cast<std::size_t>(state);
}

// -----------------------------
//  一度読んだモデルとクリップ（2026-11-06。ロード時間の短縮）。
//  モデル(FBX)の読み込みは毎回 1 秒以上かかるので、ステージを出る時に取っておき、
//  次のステージで同じ設定なら読み直さずにそのまま使う。中身は OnShutdown / LoadAnimationResources が出し入れする。
// -----------------------------
struct SharedPlayerAnimationCache
{
    std::string signature;
    std::unique_ptr<CAnimationMeshBlender> mesh;
    std::array<std::unique_ptr<CAnimationData>, static_cast<std::size_t>(PlayerAnimationState::Count)> animationData;
    std::vector<aiAnimation*> clipAnimations;
    std::vector<float> clipDurations;
    int loadedClipCount = 0;
    std::unordered_map<std::string, std::array<float, 3>> boneTranslations;
    std::unordered_map<std::string, std::array<float, 4>> boneRotations;
    std::vector<std::string> boneNames;
};
SharedPlayerAnimationCache& GetSharedPlayerAnimationCache()
{
    static SharedPlayerAnimationCache s_cache;
    return s_cache;
}

// -----------------------------
//  ファイルが存在するか確認する。
// -----------------------------
bool ExistsFile(const std::string& fileName)
{
    return !fileName.empty() && std::filesystem::exists(std::filesystem::path(fileName));
}

// -----------------------------
//  Animationの秒数を計算する。
// -----------------------------
float CalculateDurationSeconds(const aiAnimation* animation, float fallbackSeconds)
{
    if (!animation) {
        return fallbackSeconds;
    }

    const double ticksPerSecond = animation->mTicksPerSecond > 0.0
        ? animation->mTicksPerSecond
        : 30.0;

    if (ticksPerSecond <= 0.0 || animation->mDuration <= 0.0) {
        return fallbackSeconds;
    }

    return static_cast<float>(animation->mDuration / ticksPerSecond);
}

// -----------------------------
//  TPS側で移動量を持つため、Walk/DashのAnimation内水平移動を止める。
// -----------------------------
void RemoveHorizontalRootMotion(aiAnimation* animation)
{
    if (!animation) {
        return;
    }

    for (unsigned int i = 0; i < animation->mNumChannels; ++i) {
        aiNodeAnim* channel = animation->mChannels[i];
        if (!channel || channel->mNumPositionKeys == 0) {
            continue;
        }

        const std::string nodeName = channel->mNodeName.C_Str();
        if (nodeName.find("Hips") == std::string::npos
            && nodeName.find("Root") == std::string::npos) {
            continue;
        }

        const aiVector3D basePosition = channel->mPositionKeys[0].mValue;
        for (unsigned int keyIndex = 0; keyIndex < channel->mNumPositionKeys; ++keyIndex) {
            channel->mPositionKeys[keyIndex].mValue.x = basePosition.x;
            channel->mPositionKeys[keyIndex].mValue.z = basePosition.z;
        }
    }
}

bool IsWalkLoopState(PlayerAnimationState state)
{
    return state == PlayerAnimationState::WalkStart || state == PlayerAnimationState::Walk;
}

bool IsDashLoopState(PlayerAnimationState state)
{
    return state == PlayerAnimationState::DashStart || state == PlayerAnimationState::Dash;
}

// 歩き / ダッシュ / 後ろ歩きのどの「足を運び続けるクリップ」か（0=どれでもない）。
int LocomotionLoopFamily(PlayerAnimationState state)
{
    if (IsWalkLoopState(state)) {
        return 1;
    }
    if (IsDashLoopState(state)) {
        return 2;
    }
    return state == PlayerAnimationState::WalkBack ? 3 : 0;
}

// 腰のひねりをかける状態（足を運んでいる間だけ）。
bool UsesStrafeTwist(PlayerAnimationState state)
{
    return LocomotionLoopFamily(state) != 0;
}

float WrapRadians(float angle)
{
    constexpr float kPi = 3.14159265358979f;
    while (angle > kPi) {
        angle -= 2.0f * kPi;
    }
    while (angle < -kPi) {
        angle += 2.0f * kPi;
    }
    return angle;
}

// -----------------------------
//  名前に part を含む回転のチャンネルを探す（補助ノードに分かれていても、キーの一番多いものを使う）。
// -----------------------------
const aiNodeAnim* FindRotationChannel(const aiAnimation* animation, const char* part)
{
    const aiNodeAnim* best = nullptr;
    for (unsigned int i = 0; animation && i < animation->mNumChannels; ++i) {
        const aiNodeAnim* channel = animation->mChannels[i];
        if (!channel || channel->mNumRotationKeys <= 1
            || std::string(channel->mNodeName.C_Str()).find(part) == std::string::npos) {
            continue;
        }
        if (!best || channel->mNumRotationKeys > best->mNumRotationKeys) {
            best = channel;
        }
    }
    return best;
}

// 1周を 0〜1 とした位置の回転（再生と同じく、フレーム＝キーの番号）。
aiQuaternion SampleRotationAtPhase(const aiNodeAnim* channel, float phase)
{
    const unsigned int keyCount = channel->mNumRotationKeys;
    const float wrapped = phase - std::floor(phase);
    const unsigned int index = std::min(keyCount - 1, static_cast<unsigned int>(wrapped * keyCount));
    return channel->mRotationKeys[index].mValue;
}

// -----------------------------
//  クリップの中で足の運び(左右1歩ずつ = 1周)を何周しているか。太ももの回転が 1/n ずらしても同じなら n 周。
//  歩き(37コマ)は2周、ダッシュの Running(20コマ)は1周なので、「クリップの何割の所か」で位相を揃えると
//  足が合わなかった(2026-12-04 依頼者「ダッシュから歩きに戻る時の足のつながりを詰めて」)。
// -----------------------------
int CountLegCycles(const aiAnimation* animation)
{
    const aiNodeAnim* legs[2] = { FindRotationChannel(animation, "LeftUpLeg"), FindRotationChannel(animation, "RightUpLeg") };
    if (!legs[0] || !legs[1]) {
        return 1;
    }
    constexpr int kSamples = 32;
    constexpr float kSameThreshold = 0.99f;
    for (int cycles = 4; cycles >= 2; --cycles) {
        float total = 0.0f;
        for (int sample = 0; sample < kSamples; ++sample) {
            const float phase = static_cast<float>(sample) / kSamples;
            for (const aiNodeAnim* leg : legs) {
                const aiQuaternion a = SampleRotationAtPhase(leg, phase);
                const aiQuaternion b = SampleRotationAtPhase(leg, phase + 1.0f / cycles);
                total += std::abs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
            }
        }
        if (total / (kSamples * 2) >= kSameThreshold) {
            return cycles;
        }
    }
    return 1;
}

// -----------------------------
//  from の1周の位置 p と to の1周の位置 p+offset で太ももの回転が一番似る offset(0〜1) を探す。
//  歩きとダッシュで「1周の始まりがどちらの足か」が違っても、足の運びを揃えて切り替えるため。
//  位置はクリップ全体ではなく「足の運びの1周」で数える(クリップごとに周の数が違うため)。
// -----------------------------
bool FindLegPhaseOffset(const aiAnimation* from, const aiAnimation* to, float& outOffset)
{
    const float fromCycles = static_cast<float>(CountLegCycles(from));
    const float toCycles = static_cast<float>(CountLegCycles(to));
    const char* const kLegs[] = { "LeftUpLeg", "RightUpLeg" };
    const aiNodeAnim* fromLegs[2] = {};
    const aiNodeAnim* toLegs[2] = {};
    for (int leg = 0; leg < 2; ++leg) {
        fromLegs[leg] = FindRotationChannel(from, kLegs[leg]);
        toLegs[leg] = FindRotationChannel(to, kLegs[leg]);
        if (!fromLegs[leg] || !toLegs[leg]) {
            return false;
        }
    }

    constexpr int kSamples = 32;
    constexpr int kOffsets = 64;
    float bestScore = -1.0f;
    int bestOffset = 0;
    for (int offset = 0; offset < kOffsets; ++offset) {
        float score = 0.0f;
        for (int sample = 0; sample < kSamples; ++sample) {
            const float phase = static_cast<float>(sample) / kSamples;
            for (int leg = 0; leg < 2; ++leg) {
                const aiQuaternion a = SampleRotationAtPhase(fromLegs[leg], phase / fromCycles);
                const aiQuaternion b = SampleRotationAtPhase(toLegs[leg],
                    (phase + static_cast<float>(offset) / kOffsets) / toCycles);
                score += std::abs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
            }
        }
        if (score > bestScore) {
            bestScore = score;
            bestOffset = offset;
        }
    }

    outOffset = static_cast<float>(bestOffset) / kOffsets;
    return true;
}

// -----------------------------
//  ノードの初期位置（親からの骨の長さ）を名前ごとに集める。
//  FBX は Assimp で読むと位置が「名前_$AssimpFbx$_Translation」などの補助ノードに分かれることがあるので、
//  補助ノードの変換は次の本物のノードへまとめてから位置を取り出す。
// -----------------------------
void CollectNodeTranslations(
    const aiNode* node,
    const aiMatrix4x4& pendingHelper,
    std::unordered_map<std::string, std::array<float, 3>>& out,
    std::unordered_map<std::string, std::array<float, 4>>* outRotations = nullptr,
    std::vector<std::string>* outNames = nullptr)
{
    if (!node) {
        return;
    }

    const aiMatrix4x4 local = pendingHelper * node->mTransformation;
    const std::string name = node->mName.C_Str();
    if (name.find("$AssimpFbx$") != std::string::npos) {
        for (unsigned int i = 0; i < node->mNumChildren; ++i) {
            CollectNodeTranslations(node->mChildren[i], local, out, outRotations, outNames);
        }
        return;
    }

    aiVector3D scaling;
    aiQuaternion rotation;
    aiVector3D position;
    local.Decompose(scaling, rotation, position);
    out[name] = { position.x, position.y, position.z };
    if (outRotations) {
        (*outRotations)[name] = { rotation.x, rotation.y, rotation.z, rotation.w };
    }
    if (outNames) {
        outNames->push_back(name);
    }

    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        CollectNodeTranslations(node->mChildren[i], aiMatrix4x4(), out, outRotations, outNames);
    }
}

// -----------------------------
//  Clip 側のノードの初期位置を、補助ノードも含めて求める。
// -----------------------------
bool FindNodeTranslation(const aiNode* node, const aiMatrix4x4& pendingHelper, const aiString& target, aiVector3D& outPosition)
{
    if (!node) {
        return false;
    }

    const aiMatrix4x4 local = pendingHelper * node->mTransformation;
    const bool isHelper = std::string(node->mName.C_Str()).find("$AssimpFbx$") != std::string::npos;
    if (!isHelper && node->mName == target) {
        aiVector3D scaling;
        aiQuaternion rotation;
        local.Decompose(scaling, rotation, outPosition);
        return true;
    }

    const aiMatrix4x4 childPending = isHelper ? local : aiMatrix4x4();
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        if (FindNodeTranslation(node->mChildren[i], childPending, target, outPosition)) {
            return true;
        }
    }
    return false;
}

// -----------------------------
//  別の体型のキャラで作られたAnimationを、モデル自身の骨の長さに合わせる。
//  回転だけAnimationのものを使い、位置はモデルの初期位置に置き換える。
//  腰(Hips)だけは上下の動きを残すため、骨の長さの比率で縮める。
// -----------------------------
void RetargetAnimationToModel(
    aiAnimation* animation,
    const aiScene* clipScene,
    const std::unordered_map<std::string, std::array<float, 3>>& modelTranslations)
{
    if (!animation || modelTranslations.empty()) {
        return;
    }

    for (unsigned int i = 0; i < animation->mNumChannels; ++i) {
        aiNodeAnim* channel = animation->mChannels[i];
        if (!channel || channel->mNumPositionKeys == 0) {
            continue;
        }

        const auto it = modelTranslations.find(channel->mNodeName.C_Str());
        if (it == modelTranslations.end()) {
            continue;
        }
        const aiVector3D modelPosition(it->second[0], it->second[1], it->second[2]);

        const std::string nodeName = channel->mNodeName.C_Str();
        if (nodeName.find("Hips") != std::string::npos) {
            aiVector3D clipPosition;
            if (!clipScene || !FindNodeTranslation(clipScene->mRootNode, aiMatrix4x4(), channel->mNodeName, clipPosition)) {
                continue;
            }

            const float clipLength = clipPosition.Length();
            if (clipLength <= 1.0e-4f) {
                continue;
            }

            const float ratio = std::clamp(modelPosition.Length() / clipLength, 0.1f, 10.0f);
            for (unsigned int keyIndex = 0; keyIndex < channel->mNumPositionKeys; ++keyIndex) {
                channel->mPositionKeys[keyIndex].mValue *= ratio;
            }
            continue;
        }

        for (unsigned int keyIndex = 0; keyIndex < channel->mNumPositionKeys; ++keyIndex) {
            channel->mPositionKeys[keyIndex].mValue = modelPosition;
        }
    }
}
}

#pragma endregion

// -----------------------------
//  Debug表示用に状態名を文字列へ変換する。
// -----------------------------
const char* PlayerAnimationStateToString(PlayerAnimationState state)
{
    switch (state) {
    case PlayerAnimationState::Idle:
        return "Idle";
    case PlayerAnimationState::WalkStart:
        return "WalkStart";
    case PlayerAnimationState::Walk:
        return "Walk";
    case PlayerAnimationState::WalkStop:
        return "WalkStop";
    case PlayerAnimationState::DashStart:
        return "DashStart";
    case PlayerAnimationState::Dash:
        return "Dash";
    case PlayerAnimationState::DashFin:
        return "DashFin";
    case PlayerAnimationState::Jump:
        return "Jump";
    case PlayerAnimationState::Climb:
        return "Climb";
    case PlayerAnimationState::WalkBack:
        return "WalkBack";
    default:
        return "Unknown";
    }
}

// -----------------------------
//  PlayerAnimationComponentを作成する。
// -----------------------------
PlayerAnimationComponent::PlayerAnimationComponent()
{
    BuildClipSettings();
}

PlayerAnimationComponent::PlayerAnimationComponent(PlayerAnimationSetupDesc setup)
    : m_setup(std::move(setup))
{
    BuildClipSettings();
}

// -----------------------------
//  PlayerAnimationComponentを破棄する。
// -----------------------------
PlayerAnimationComponent::~PlayerAnimationComponent() = default;

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  Animation素材の配置情報を設定する。
// -----------------------------
void PlayerAnimationComponent::SetAnimationSetup(const PlayerAnimationSetupDesc& setup)
{
    m_setup = setup;
    BuildClipSettings();

    if (IsInitialized()) {
        ReloadAnimationResources();
    }
}

// -----------------------------
//  操作状態を取得するControllerを設定する。
// -----------------------------
void PlayerAnimationComponent::SetController(PlayerControllerComponent* controllerComponent)
{
    // 所有権はGameObject側に残し、AnimationComponentは状態参照だけを行う。
    m_controllerComponent = controllerComponent;
}

// -----------------------------
//  接地状態を取得するGroundCollisionを設定する。
// -----------------------------
void PlayerAnimationComponent::SetGroundCollision(PlayerGroundCollisionComponent* groundCollisionComponent)
{
    // 接地中かどうかを見て、JumpからLocomotionへ戻すために使う。
    m_groundCollisionComponent = groundCollisionComponent;
}

// -----------------------------
//  Change Player animation state.
// -----------------------------
void PlayerAnimationComponent::ChangeState(PlayerAnimationState nextState)
{
    if (m_animationReady && !CanEnterStateBeforeClipReady(nextState)) {
        nextState = SelectPlayableState(nextState);
    }

    if (nextState == m_currentState) {
        return;
    }

    const PlayerAnimationState previousState = m_currentState;
    const AnimationClip* previousClip = HasClip(previousState)
        ? &m_clips[ToClipIndex(previousState)]
        : nullptr;
    const AnimationClip& nextClip = m_clips[ToClipIndex(nextState)];
    aiAnimation* previousAnimation = previousClip ? previousClip->animation : nullptr;
    aiAnimation* nextAnimation = nextClip.animation;
    const float previousFrame = m_animationObject ? m_animationObject->GetCurrentFrame() : 0.0f;
    const bool canContinueSameSource = previousClip
        && previousClip->fileName == nextClip.fileName
        && m_animationObject != nullptr;

    m_currentState = nextState;
    m_stateElapsedSeconds = 0.0f;
    m_isBlending = false;

    if (!m_animationReady || !m_animationMesh || !nextAnimation) {
        return;
    }

    if ((previousAnimation == nextAnimation || canContinueSameSource) && m_animationObject) {
        m_animationMesh->SetCurentAnimation(nextAnimation);
        return;
    }

    m_animationObject = std::make_unique<CAnimationObject>();
    m_animationObject->SetAnimationMesh(m_animationMesh.get());
    m_animationObject->Init();
    m_animationObject->ResetFrame(GetAnimationStartFrame(nextState));

    // 歩き・ダッシュ・後ろ歩きの間は足の運びを揃えて始める（揃えないと混ぜている間に足が交差して見える）
    if (m_setup.syncLocomotionPhase && previousClip
        && LocomotionLoopFamily(previousState) != 0 && LocomotionLoopFamily(nextState) != 0
        && LocomotionLoopFamily(previousState) != LocomotionLoopFamily(nextState)) {
        const float syncedFrame = CalculatePhaseSyncedStartFrame(*previousClip, previousFrame, nextClip);
        if (syncedFrame >= 0.0f) {
            m_animationObject->ResetFrame(syncedFrame);
        }
    }

    m_animationMesh->SetCurentAnimation(nextAnimation);

    // ダッシュの始まり / 終わりは、参考動画に合わせて切り替えの時間を変える
    float blendSeconds = m_setup.transitionBlendSeconds;
    if (IsDashLoopState(nextState) && !IsDashLoopState(previousState)) {
        blendSeconds = m_setup.dashStartBlendSeconds;
    }
    else if (IsDashLoopState(previousState) && !IsDashLoopState(nextState)) {
        blendSeconds = m_setup.dashStopBlendSeconds;
    }

    if (previousAnimation && blendSeconds > 0.0f) {
        m_blendFromAnimation = previousAnimation;
        m_blendFromFrame = previousFrame;
        m_blendFromPlaybackSpeed = previousClip ? previousClip->playbackSpeed : 1.0f;
        m_blendFromLoop = previousClip ? previousClip->loop : true;
        m_blendFromState = previousState;
        m_blendElapsedSeconds = 0.0f;
        m_blendDurationSeconds = blendSeconds;
        m_isBlending = true;
    }
}

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

// -----------------------------
//  現在のAnimation状態名を取得する。
// -----------------------------
const char* PlayerAnimationComponent::GetCurrentStateName() const
{
    return PlayerAnimationStateToString(m_currentState);
}

// -----------------------------
//  指定状態のClipが読み込まれているか確認する。
// -----------------------------
bool PlayerAnimationComponent::HasClip(PlayerAnimationState state) const
{
    if (state == PlayerAnimationState::Count) {
        return false;
    }

    return m_clips[ToClipIndex(state)].animation != nullptr;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void PlayerAnimationComponent::OnInitialize()
{
    if (!m_setup.enabled) {
        return;
    }

    EnsureSkinningShader();
    m_animationReady = LoadAnimationResources();


    if (m_animationReady && m_animationMesh) {
        m_currentState = SelectPlayableState(m_currentState);
        if (HasClip(m_currentState)) {
            m_animationMesh->SetCurentAnimation(m_clips[ToClipIndex(m_currentState)].animation);
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerAnimationComponent::OnUpdate(uint64_t deltatime)
{
    // やられた時の演出の間は、その時の姿勢のまま止める(読み込み途中のクリップだけは受け取る)。
    if (m_drawOverride) {
        UpdateDeferredClipLoading();
        return;
    }
    const float deltaSeconds = CalculateDeltaSeconds(deltatime);
    m_stateElapsedSeconds += deltaSeconds;

    UpdateDeferredClipLoading();
    UpdateOverlay(deltaSeconds);

    // 足が地面から離れて下へ動き続けている時間を数える（足場から落ちたかの判定）
    if (m_groundCollisionComponent && !m_groundCollisionComponent->IsGrounded()
        && m_groundCollisionComponent->GetVerticalVelocity() < 0.0f) {
        m_ungroundedFallSeconds += deltaSeconds;
    }
    else {
        m_ungroundedFallSeconds = 0.0f;
    }

    // 実際に水平に動いた速さを測る。ダッシュ中でも壁に押し付けてほとんど進んでいない間は、
    // 前かがみの姿勢をやめて歩きにする（頭と胸が壁にめり込むため。2026-11-09 依頼者指摘）。
    // 切り替わりがちらつかないよう、止まったとみなす速さと動き出したとみなす速さを分ける。
    // 1フレームごとの差だと、壁に押し付けた時の「進む → 押し戻される」の行ったり来たりを動いていると数えてしまうので、
    // 少し前(約0.25秒前)の位置からどれだけ進んだかで測る。
    if (GameObject* owner = GetGameObject()) {
        const Vector3 position = owner->GetTransform().GetPosition();
        m_speedSampleClock += deltaSeconds;
        m_speedSamples[m_speedSampleHead] = { m_speedSampleClock, position };
        m_speedSampleHead = (m_speedSampleHead + 1) % kSpeedSampleCount;
        m_speedSampleCount = std::min(m_speedSampleCount + 1, kSpeedSampleCount);
        constexpr float kSpeedWindowSeconds = 0.25f;
        // 窓の中でいちばん古い記録(0.25秒より前なら、それより新しい中でいちばん古い物)と比べる。
        int oldest = -1;
        for (int k = 0; k < m_speedSampleCount; ++k) {
            const int index = (m_speedSampleHead - 1 - k + kSpeedSampleCount * 2) % kSpeedSampleCount;
            if (m_speedSampleClock - m_speedSamples[index].time > kSpeedWindowSeconds) {
                break;
            }
            oldest = index;
        }
        if (oldest >= 0) {
            const float span = m_speedSampleClock - m_speedSamples[oldest].time;
            if (span > 0.05f) {
                const float dx = position.x - m_speedSamples[oldest].position.x;
                const float dz = position.z - m_speedSamples[oldest].position.z;
                m_actualHorizontalSpeed = std::sqrt(dx * dx + dz * dz) / span;
            }
        }
    }
    constexpr float kDashBlockedSpeed = 50.0f;    // これより遅いと、壁で止まっているとみなす
    constexpr float kDashUnblockedSpeed = 90.0f;  // これより速くなったら、また前かがみで走る
    constexpr float kDashBlockedCheckDelay = 0.25f;  // ダッシュを始めてから、止まっているかを見始めるまでの秒数
    const bool dashing = m_controllerComponent && m_controllerComponent->IsDashing() && m_controllerComponent->IsMoving();
    if (!dashing) {
        m_dashBlockedByWall = false;
        m_dashHeldSeconds = 0.0f;
    }
    else {
        m_dashHeldSeconds += deltaSeconds;
        if (m_dashBlockedByWall) {
            m_dashBlockedByWall = m_actualHorizontalSpeed < kDashUnblockedSpeed;
        }
        else if (m_dashHeldSeconds > kDashBlockedCheckDelay) {
            // 走り出した直後(走り始めの姿勢を重ねる間・速さが上がり切っていない間)は止まっているとみなさない。
            m_dashBlockedByWall = m_actualHorizontalSpeed < kDashBlockedSpeed;
        }
    }

    const PlayerAnimationState previousState = m_currentState;
    ChangeState(ResolveNextState());

    if (m_setup.keyframeJump && previousState != m_currentState) {
        if (m_currentState == PlayerAnimationState::Jump) {
            // 踏み切った高さを覚えておく（同じ高さへ着地する前提で、着地までの残り時間を見積もる）
            if (GameObject* owner = GetGameObject()) {
                m_airLayer.takeoffY = owner->GetTransform().GetPosition().y;
            }
            // 踏み切っていない（足場から落ちた）時は、最初から落ちている姿勢にする
            m_airLayer.fromLedge = !m_controllerComponent || !m_controllerComponent->IsJumpRequested();
            m_airLayer.phase = m_airLayer.fromLedge ? std::clamp(m_setup.ledgeFallAirPhase, 0.0f, 1.0f) : 0.0f;
        }
        else if (previousState == PlayerAnimationState::Jump) {
            // 着地した瞬間に軽く沈む（参考動画のように、ほんの少しだけ）
            PlayOverlayClip(m_setup.jumpLandClipName);
        }
    }
    if (previousState != m_currentState) {
        PlayDashTransitionOverlay(previousState);
    }
    UpdateStrafeTwist(deltaSeconds);
    UpdateLocomotionStyle(deltaSeconds);
    UpdateAirLayer(deltaSeconds);
    UpdateBuildLayer(deltaSeconds);

    if (!m_animationReady || !m_animationObject || !HasClip(m_currentState)) {
        return;
    }

    UpdateAnimationObject(deltatime, deltaSeconds);
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void PlayerAnimationComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_animationReady || !m_animationObject || m_modelHidden) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    CShader* shader = ShaderManager::Get<CShader>(kSkinShaderName);
    if (shader) {
        shader->SetGPU();
    }

    // モデル(Mixamo FBX)は Y-up でそのまま直立するため、描画側での軸補正回転は持たない。
    // Player の直立姿勢・向きは TransformComponent の回転(Yaw)だけで表現する。
    Matrix4x4 worldMatrix = Matrix4x4::CreateScale(m_setup.modelScaleMultiplier)
        * owner->GetTransform().GetWorldMatrix();
    if (m_drawOverride) {
        // やられた時の演出: 見た目だけ、指定の位置と向きで描く。
        const Vector3 scale = owner->GetTransform().GetScale();
        worldMatrix = Matrix4x4::CreateScale(m_setup.modelScaleMultiplier)
            * Matrix4x4::CreateScale(scale)
            * Matrix4x4::CreateFromYawPitchRoll(m_drawOverrideYaw, 0.0f, 0.0f)   // TransformComponent(SRT) と同じ作り方
            * Matrix4x4::CreateTranslation(m_drawOverridePosition);
    }
    Renderer::SetWorldMatrix(&worldMatrix);
    m_animationObject->Draw();

    // 建築モードの持ち物（設計図・鉛筆）を手に描く
    DrawBuildProps(worldMatrix);
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void PlayerAnimationComponent::OnShutdown()
{
    ResetDeferredClipLoading();
    // 読み終わったモデルとクリップは、次のステージで使えるように取っておく。
    StashSharedResources();
    m_animationReady = false;
    m_loadedClipCount = 0;
    m_isBlending = false;
    m_overlay = OverlayState{};
    m_customClips.clear();
    m_idleKeyRotations.clear();
    m_propBox.reset();
    m_blendFromAnimation = nullptr;
    m_animationObject.reset();
    m_animationMesh.reset();
    for (auto& animationData : m_animationData) {
        animationData.reset();
    }
    for (auto& clip : m_clips) {
        clip.animation = nullptr;
        clip.durationSeconds = 0.0f;
    }
}

// -----------------------------
//  初期化処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

// -----------------------------
//  Player用のスキニングShaderを準備する。
// -----------------------------
void PlayerAnimationComponent::EnsureSkinningShader()
{
    if (ShaderManager::Contains(kSkinShaderName)) {
        m_skinShaderReady = true;
        return;
    }

    auto shader = std::make_unique<CShader>();
    shader->Create(
        "shader/vertexLightingOneSkinVS.hlsl",
        "shader/vertexLightingPS.hlsl");

    m_skinShaderReady = ShaderManager::Register<CShader>(kSkinShaderName, std::move(shader))
        || ShaderManager::Contains(kSkinShaderName);
}

// -----------------------------
//  Animation用モデルとClipを読み込む。
// -----------------------------
bool PlayerAnimationComponent::LoadAnimationResources()
{
    ResetDeferredClipLoading();

    m_loadedClipCount = 0;
    for (auto& animationData : m_animationData) {
        animationData.reset();
    }
    for (auto& clip : m_clips) {
        clip.animation = nullptr;
        clip.durationSeconds = 0.0f;
    }

    if (!m_skinShaderReady || !ExistsFile(m_setup.modelFileName)) {
        return false;
    }

    // 前のステージで読んだモデルとクリップが同じ設定なら、読み直さずにそのまま使う。
    if (TryRestoreSharedResources()) {
        return true;
    }

    m_animationMesh = std::make_unique<CAnimationMeshBlender>();
    m_animationObject = std::make_unique<CAnimationObject>();

    m_animationMesh->Load(m_setup.modelFileName, m_setup.textureDirectory);
    if (!ValidateSkinWeights()) {
        m_animationObject.reset();
        m_animationMesh.reset();
        return false;
    }

    ApplyModelColorOverride();
    CollectModelBoneTranslations();
    LoadCustomClips();

    // 自作アニメーション（キーフレーム）を Mixamo の姿勢の上に重ねる差し込み口
    m_animationMesh->SetLocalPoseModifier(
        [this](std::unordered_map<std::string, SRTQ>& localPose) { ApplyOverlayToPose(localPose); });

    m_animationObject->SetAnimationMesh(m_animationMesh.get());
    m_animationObject->Init();

    m_deferredClipLoadingComplete = false;
    m_nextDeferredClipLoadIndex = 0;
    StartNextDeferredClipLoad();

    return true;
}

// -----------------------------
//  Build clip settings from setup.
// -----------------------------
void PlayerAnimationComponent::BuildClipSettings()
{
#if GAME_ENABLE_DEBUG_UI
    // 自走検証でダッシュのクリップを差し替えて測る(環境変数 TPS_DASH_CLIP にファイルのパス。2026-12-04)
    {
        char* dashClip = nullptr;
        size_t dashClipLength = 0;
        if (_dupenv_s(&dashClip, &dashClipLength, "TPS_DASH_CLIP") == 0 && dashClip && dashClip[0] != '\0') {
            m_setup.dashAnimationFileName = dashClip;
            m_setup.dashStartAnimationFileName = dashClip;
        }
        free(dashClip);
    }
#endif
    const std::string walkStartFileName = m_setup.walkStartAnimationFileName.empty()
        ? m_setup.walkAnimationFileName
        : m_setup.walkStartAnimationFileName;

    m_clips[ToClipIndex(PlayerAnimationState::Idle)] = {
        "Idle",
        m_setup.idleAnimationFileName,
        true,
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::WalkStart)] = {
        "WalkStart",
        walkStartFileName,
        false,
        1.0f,
        m_setup.walkStartDurationSeconds,
        0.0f,
        m_setup.walkStartDurationSeconds,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::Walk)] = {
        "Walk",
        m_setup.walkAnimationFileName,
        true,
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::WalkStop)] = {
        "WalkStop",
        m_setup.walkStopAnimationFileName,
        false,
        1.0f,
        m_setup.walkStopDurationSeconds,
        0.0f,
        m_setup.walkStopDurationSeconds,
        nullptr
    };

    // Dash と同じファイルを途中から始めることがあるので、ループ扱いにする（最後のフレームで止まらないように）
    m_clips[ToClipIndex(PlayerAnimationState::DashStart)] = {
        "DashStart",
        m_setup.dashStartAnimationFileName,
        m_setup.dashStartAnimationFileName == m_setup.dashAnimationFileName,
        1.0f,
        m_setup.dashStartDurationSeconds,
        0.0f,
        m_setup.dashStartDurationSeconds,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::Dash)] = {
        "Dash",
        m_setup.dashAnimationFileName,
        true,
        m_setup.dashPlaybackSpeed,
        0.0f,
        0.0f,
        0.0f,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::DashFin)] = {
        "DashFin",
        m_setup.idleAnimationFileName,
        false,
        1.0f,
        m_setup.dashFinDurationSeconds,
        0.0f,
        m_setup.dashFinDurationSeconds,
        nullptr
    };

    // keyframeJump の時は、空中の土台に待機のクリップを使う（足の曲げ伸ばしは JumpAir を重ねる）
    m_clips[ToClipIndex(PlayerAnimationState::Jump)] = {
        "Jump",
        m_setup.keyframeJump ? m_setup.idleAnimationFileName : m_setup.jumpAnimationFileName,
        m_setup.keyframeJump,
        1.0f,
        m_setup.jumpFallbackDurationSeconds,
        0.0f,
        0.0f,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::Climb)] = {
        "Climb",
        m_setup.climbAnimationFileName,
        false,
        1.0f,
        m_setup.climbFallbackDurationSeconds,
        0.0f,
        0.0f,
        nullptr
    };

    m_clips[ToClipIndex(PlayerAnimationState::WalkBack)] = {
        "WalkBack",
        m_setup.walkBackAnimationFileName,
        true,
        1.0f,
        0.0f,
        0.0f,
        0.0f,
        nullptr
    };
}

bool PlayerAnimationComponent::LoadClip(PlayerAnimationState state)
{
    AnimationClip& clip = m_clips[ToClipIndex(state)];
    if (!ExistsFile(clip.fileName)) {
        clip.animation = nullptr;
        clip.durationSeconds = 0.0f;
        return false;
    }

    auto clipAnimationData = std::make_unique<CAnimationData>();
    const aiScene* scene = clipAnimationData->LoadAnimation(clip.fileName, clip.name);
    if (!scene || scene->mNumAnimations == 0) {
        return false;
    }

    return ApplyLoadedClip(state, std::move(clipAnimationData));
}

bool PlayerAnimationComponent::ApplyLoadedClip(
    PlayerAnimationState state,
    std::unique_ptr<CAnimationData> clipAnimationData)
{
    AnimationClip& clip = m_clips[ToClipIndex(state)];
    clip.animation = nullptr;
    clip.durationSeconds = 0.0f;

    if (!clipAnimationData) {
        return false;
    }

    const aiScene* scene = clipAnimationData->GetAiScene(clip.name);
    if (!scene || scene->mNumAnimations == 0) {
        return false;
    }

    clip.animation = clipAnimationData->GetAnimation(clip.name.c_str(), 0);
    if (m_setup.retargetClipsToModel) {
        RetargetAnimationToModel(clip.animation, scene, m_modelBoneTranslations);
    }
    if (state == PlayerAnimationState::WalkStart
        || state == PlayerAnimationState::Walk
        || state == PlayerAnimationState::WalkStop
        || state == PlayerAnimationState::DashStart
        || state == PlayerAnimationState::Dash
        || state == PlayerAnimationState::DashFin
        || state == PlayerAnimationState::WalkBack) {
        RemoveHorizontalRootMotion(clip.animation);
    }

    clip.durationSeconds = CalculateDurationSeconds(clip.animation, clip.fallbackDurationSeconds);
    if (state == PlayerAnimationState::Jump && m_setup.jumpStartFrame > 0.0f) {
        const float skippedSeconds = m_setup.jumpStartFrame / std::max(1.0f, m_setup.animationFrameRate);
        clip.durationSeconds = std::max(0.0f, clip.durationSeconds - skippedSeconds);
    }
    if (clip.maxDurationSeconds > 0.0f) {
        clip.durationSeconds = std::min(clip.durationSeconds, clip.maxDurationSeconds);
    }

    m_animationData[ToClipIndex(state)] = std::move(clipAnimationData);
    return clip.animation != nullptr;
}

bool PlayerAnimationComponent::ShareWalkStartFromWalkClip()
{
    AnimationClip& walkClip = m_clips[ToClipIndex(PlayerAnimationState::Walk)];
    AnimationClip& walkStartClip = m_clips[ToClipIndex(PlayerAnimationState::WalkStart)];

    if (walkStartClip.animation || !walkClip.animation) {
        return false;
    }

    if (walkStartClip.fileName != walkClip.fileName) {
        return false;
    }

    walkStartClip.animation = walkClip.animation;
    walkStartClip.durationSeconds = CalculateDurationSeconds(
        walkStartClip.animation,
        walkStartClip.fallbackDurationSeconds);
    if (walkStartClip.maxDurationSeconds > 0.0f) {
        walkStartClip.durationSeconds = std::min(
            walkStartClip.durationSeconds,
            walkStartClip.maxDurationSeconds);
    }

    return true;
}

bool PlayerAnimationComponent::ShareDashFinFromIdleClip()
{
    AnimationClip& idleClip = m_clips[ToClipIndex(PlayerAnimationState::Idle)];
    AnimationClip& dashFinClip = m_clips[ToClipIndex(PlayerAnimationState::DashFin)];

    if (dashFinClip.animation || !idleClip.animation) {
        return false;
    }

    if (dashFinClip.fileName != idleClip.fileName) {
        return false;
    }

    dashFinClip.animation = idleClip.animation;
    dashFinClip.durationSeconds = CalculateDurationSeconds(
        dashFinClip.animation,
        dashFinClip.fallbackDurationSeconds);
    if (dashFinClip.maxDurationSeconds > 0.0f) {
        dashFinClip.durationSeconds = std::min(
            dashFinClip.durationSeconds,
            dashFinClip.maxDurationSeconds);
    }

    return true;
}

// -----------------------------
//  横・斜めへ動く時の腰のひねりを、動く向きへ追いつかせる。
//  前寄り: 動く向きそのもの / 後ろ歩き: 真後ろからのずれ。どちらも上限で止める。足を運んでいない時は 0 へ戻す。
// -----------------------------
void PlayerAnimationComponent::UpdateStrafeTwist(float deltaSeconds)
{
    constexpr float kPi = 3.14159265358979f;
    constexpr float kDegToRad = kPi / 180.0f;

    // 足の運びの位置（1周＝左右1歩ずつ）。一歩ごとの肩の揺れを足に合わせるため
    m_strafeDeltaSeconds = std::max(0.0f, deltaSeconds);
    if (m_animationObject && HasClip(m_currentState)) {
        const aiNodeAnim* leg = FindRotationChannel(m_clips[ToClipIndex(m_currentState)].animation, "LeftUpLeg");
        if (leg) {
            const float phase = std::max(0.0f, m_animationObject->GetCurrentFrame())
                / static_cast<float>(leg->mNumRotationKeys);
            m_strafeStepPhase = phase - std::floor(phase);
        }
    }

    if (m_strafeYawOverride) {
        m_strafeYaw = m_strafeYawOverrideDegrees * kDegToRad;
        return;
    }

    float target = 0.0f;
    if (m_controllerComponent && m_controllerComponent->IsMoving() && UsesStrafeTwist(m_currentState)) {
        float angle = m_controllerComponent->GetLocalMoveAngle();
        if (m_currentState == PlayerAnimationState::WalkBack) {
            angle = WrapRadians(angle - kPi);
        }
        const float limit = std::clamp(m_setup.strafeHipYawMaxDegrees, 0.0f, 90.0f) * kDegToRad;
        target = std::clamp(angle, -limit, limit);
    }

    const float response = std::max(0.0f, m_setup.strafeTwistResponse);
    const float rate = 1.0f - std::exp(-response * std::max(0.0f, deltaSeconds));
    m_strafeYaw += (target - m_strafeYaw) * rate;
}

// -----------------------------
//  腰から下を m_strafeYaw だけ縦の軸まわりにひねり、背骨の3本で上半身をほぼ正面へ戻す。
//  横歩きの上半身（参考動画 4.8〜5.5秒）: 胸は進む向きへ少し回り、進む向きへ傾き、一歩ごとに肩が揺れる。
//  腕は前後に大きく振らず、肘を曲げて体の前に構える（StrafeUpper.clip.txt）。
// -----------------------------
void PlayerAnimationComponent::ApplyStrafeTwist(std::unordered_map<std::string, SRTQ>& localPose) const
{
    static const char* const kArmBones[] = {
        "mixamorig:LeftArm", "mixamorig:RightArm", "mixamorig:LeftForeArm", "mixamorig:RightForeArm" };

    if (std::abs(m_strafeYaw) < 0.0005f) {
        m_strafeArmAverage.clear();
        return;
    }

    constexpr float kPi = 3.14159265358979f;
    constexpr float kDegToRad = kPi / 180.0f;
    const float limit = std::max(1.0f, std::clamp(m_setup.strafeHipYawMaxDegrees, 0.0f, 90.0f)) * kDegToRad;
    // 横歩きの効き具合（0=前後へ歩く / 1=真横）と、右へ(+1)か左へ(-1)か
    const float amount = std::clamp(std::abs(m_strafeYaw) / limit, 0.0f, 1.0f);
    const float side = (m_strafeYaw >= 0.0f) ? 1.0f : -1.0f;

    const auto rotate = [&localPose](const char* boneName, float yaw, float roll) {
        const auto it = localPose.find(boneName);
        if (it == localPose.end()) {
            return;
        }
        // ずらし回転は骨のローカル軸で先にかける（ApplyClipLayer と同じ順番）。roll + で右へ傾く
        const Quaternion offset = Quaternion::CreateFromYawPitchRoll(yaw, 0.0f, roll);
        it->second.quat = offset * it->second.quat;
    };

    // 進む向きへの傾き＋一歩ごとの肩の揺れ（1周で左右2歩なので 2 回揺れる）
    const float sway = std::sin(m_strafeStepPhase * 4.0f * kPi);
    const float roll = amount * (side * m_setup.strafeLeanDegrees + sway * m_setup.strafeSwayDegrees) * kDegToRad;

    const float counter = -m_strafeYaw * std::clamp(m_setup.strafeTorsoCounterRatio, 0.0f, 1.0f) / 3.0f;
    // 腰の骨の Y が縦（Z で回すと体が寝る）。+ で右を向く（モデルの正面は -Z・右は -X）
    rotate("mixamorig:Hips", m_strafeYaw, 0.0f);
    rotate("mixamorig:Spine", counter, roll / 3.0f);
    rotate("mixamorig:Spine1", counter, roll / 3.0f);
    rotate("mixamorig:Spine2", counter, roll / 3.0f);

    // 腕の前後の振りを抑える: 振りをならした平均の姿勢へ寄せる
    const float damping = std::clamp(m_setup.strafeArmSwingDamping, 0.0f, 1.0f) * amount;
    const float follow = 1.0f - std::exp(-6.0f * m_strafeDeltaSeconds);
    for (const char* bone : kArmBones) {
        const auto it = localPose.find(bone);
        if (it == localPose.end()) {
            continue;
        }
        auto average = m_strafeArmAverage.find(bone);
        if (average == m_strafeArmAverage.end()) {
            average = m_strafeArmAverage.emplace(bone, it->second.quat).first;
        }
        else {
            average->second = Quaternion::Slerp(average->second, it->second.quat, follow);
        }
        it->second.quat = Quaternion::Slerp(it->second.quat, average->second, damping);
    }

    // 腕を体の前に構える
    if (const CAnimationClip* upper = FindCustomClip(m_setup.strafeUpperClipName)) {
        ApplyClipLayer(localPose, *upper, 0.0f, amount);
    }
}

float PlayerAnimationComponent::GetLegBlendMatch() const
{
    if (!m_isBlending || !m_blendFromAnimation || !m_animationObject || !HasClip(m_currentState)) {
        return -1.0f;
    }

    const aiAnimation* toAnimation = m_clips[ToClipIndex(m_currentState)].animation;
    const float toFrame = m_animationObject->GetCurrentFrame();
    float total = 0.0f;
    for (const char* leg : { "LeftUpLeg", "RightUpLeg" }) {
        const aiNodeAnim* fromChannel = FindRotationChannel(m_blendFromAnimation, leg);
        const aiNodeAnim* toChannel = FindRotationChannel(toAnimation, leg);
        if (!fromChannel || !toChannel) {
            return -1.0f;
        }
        // 再生と同じく、フレーム＝キーの番号として1周で折り返す
        const aiQuaternion a = SampleRotationAtPhase(fromChannel,
            std::max(0.0f, m_blendFromFrame) / static_cast<float>(fromChannel->mNumRotationKeys));
        const aiQuaternion b = SampleRotationAtPhase(toChannel,
            std::max(0.0f, toFrame) / static_cast<float>(toChannel->mNumRotationKeys));
        total += std::abs(a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z);
    }
    return total * 0.5f;
}

// -----------------------------
//  ダッシュのクリップの指を、歩きのクリップの指の曲がり(平均)にそろえる(2026-12-04 依頼者
//  「歩きは指がちょい曲がっている・ダッシュは指がピーンとしていて差が気になる。歩きと同じぐらいに」)。
//  Mixamo の Running は指を伸ばしたままなので、指の骨(Thumb・Index・Middle・Ring・Pinky)の回りのキーを
//  全部、歩きの同じ骨の回りの平均に置き換える。読み込んだクリップそのものを書き換えるので、
//  次のステージで使い回す時もそのまま(同じ値で書き直すだけなので、何度呼んでも同じ)。
// -----------------------------
void PlayerAnimationComponent::MatchDashFingersToWalk()
{
    if (!m_setup.dashFingersFromWalk) {
        return;
    }
    const aiAnimation* walk = m_clips[ToClipIndex(PlayerAnimationState::Walk)].animation;
    aiAnimation* dash = m_clips[ToClipIndex(PlayerAnimationState::Dash)].animation;
    if (!walk || !dash || walk == dash) {
        return;
    }
    static const char* const kFingers[] = { "Thumb", "Index", "Middle", "Ring", "Pinky" };
    const auto isFinger = [](const std::string& name) {
        if (name.find("Hand") == std::string::npos) {
            return false;
        }
        for (const char* finger : kFingers) {
            if (name.find(finger) != std::string::npos) {
                return true;
            }
        }
        return false;
    };
    for (unsigned int i = 0; i < dash->mNumChannels; ++i) {
        aiNodeAnim* dashChannel = dash->mChannels[i];
        if (!dashChannel || dashChannel->mNumRotationKeys == 0 || !isFinger(dashChannel->mNodeName.C_Str())) {
            continue;
        }
        const aiNodeAnim* walkChannel = nullptr;
        for (unsigned int j = 0; j < walk->mNumChannels; ++j) {
            const aiNodeAnim* c = walk->mChannels[j];
            if (c && c->mNumRotationKeys > 0 && c->mNodeName == dashChannel->mNodeName) {
                walkChannel = c;
                break;
            }
        }
        if (!walkChannel) {
            continue;
        }
        // 歩きの回りの平均(向きを最初のキーにそろえて足し、長さ1に戻す)
        const aiQuaternion first = walkChannel->mRotationKeys[0].mValue;
        float w = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
        for (unsigned int k = 0; k < walkChannel->mNumRotationKeys; ++k) {
            const aiQuaternion q = walkChannel->mRotationKeys[k].mValue;
            const float sign = (q.w * first.w + q.x * first.x + q.y * first.y + q.z * first.z) < 0.0f ? -1.0f : 1.0f;
            w += q.w * sign;
            x += q.x * sign;
            y += q.y * sign;
            z += q.z * sign;
        }
        const float length = std::sqrt(w * w + x * x + y * y + z * z);
        if (!std::isfinite(length) || length < 1.0e-6f) {
            continue;
        }
        const aiQuaternion average(w / length, x / length, y / length, z / length);
        for (unsigned int k = 0; k < dashChannel->mNumRotationKeys; ++k) {
            dashChannel->mRotationKeys[k].mValue = average;
        }
    }
}

bool PlayerAnimationComponent::ShareDashStartFromDashClip()
{
    AnimationClip& dashClip = m_clips[ToClipIndex(PlayerAnimationState::Dash)];
    AnimationClip& dashStartClip = m_clips[ToClipIndex(PlayerAnimationState::DashStart)];

    if (dashStartClip.animation || !dashClip.animation) {
        return false;
    }

    if (dashStartClip.fileName != dashClip.fileName) {
        return false;
    }

    dashStartClip.animation = dashClip.animation;
    dashStartClip.durationSeconds = CalculateDurationSeconds(
        dashStartClip.animation,
        dashStartClip.fallbackDurationSeconds);
    if (dashStartClip.maxDurationSeconds > 0.0f) {
        dashStartClip.durationSeconds = std::min(
            dashStartClip.durationSeconds,
            dashStartClip.maxDurationSeconds);
    }

    return true;
}

// -----------------------------
//  歩き⇔ダッシュの切り替えで、次のクリップを始めるフレームを決める（揃えられない時は -1）。
//  前のクリップの「1周のどこか」に、2本の足の運びのずれを足して、次のクリップの同じ所から始める。
// -----------------------------
float PlayerAnimationComponent::CalculatePhaseSyncedStartFrame(const AnimationClip& previousClip,
    float previousFrame, const AnimationClip& nextClip) const
{
    const aiNodeAnim* previousLeg = FindRotationChannel(previousClip.animation, "LeftUpLeg");
    const aiNodeAnim* nextLeg = FindRotationChannel(nextClip.animation, "LeftUpLeg");
    float offset = 0.0f;
    if (!previousLeg || !nextLeg
        || !FindLegPhaseOffset(previousClip.animation, nextClip.animation, offset)) {
        return -1.0f;
    }

    // 足の運びの1周の中の位置でそろえる(クリップごとに周の数が違う。歩き2周・Running 1周)。
    const float previousCycles = static_cast<float>(CountLegCycles(previousClip.animation));
    const float nextCycles = static_cast<float>(CountLegCycles(nextClip.animation));
    float previousPhase = std::max(0.0f, previousFrame) / static_cast<float>(previousLeg->mNumRotationKeys) * previousCycles;
    previousPhase -= std::floor(previousPhase);
    float nextPhase = previousPhase + offset;
    nextPhase -= std::floor(nextPhase);
    return nextPhase / nextCycles * static_cast<float>(nextLeg->mNumRotationKeys);
}

// -----------------------------
//  ダッシュの始まり / 終わりに、自作クリップを1回だけ重ねる。
//  始まり: 前傾を一瞬強める（加速） / 終わり: 上体が起きて落ち着く。
//  建築の腕振り・着地・エディタのプレビューなど、ほかの重ね再生中は邪魔しない。
// -----------------------------
void PlayerAnimationComponent::PlayDashTransitionOverlay(PlayerAnimationState previousState)
{
    const bool startedDash = IsDashLoopState(m_currentState) && !IsDashLoopState(previousState);
    const bool stoppedDash = IsDashLoopState(previousState) && !IsDashLoopState(m_currentState)
        && m_currentState != PlayerAnimationState::Jump
        && m_currentState != PlayerAnimationState::Climb;
    if (!startedDash && !stoppedDash) {
        return;
    }

    if (m_overlay.clip) {
        const std::string& playing = m_overlay.clip->m_name;
        if (m_overlay.manual
            || (playing != m_setup.dashStartClipName && playing != m_setup.dashStopClipName)) {
            return;
        }
    }

    PlayOverlayClip(startedDash ? m_setup.dashStartClipName : m_setup.dashStopClipName);
}

void PlayerAnimationComponent::ResetDeferredClipLoading()
{
    if (m_deferredClipLoadFuture.valid()) {
        m_deferredClipLoadFuture.wait();
        (void)m_deferredClipLoadFuture.get();
    }

    m_deferredClipLoadState = PlayerAnimationState::Count;
    m_nextDeferredClipLoadIndex = 0;
    m_deferredClipLoadingComplete = true;
}

void PlayerAnimationComponent::StartNextDeferredClipLoad()
{
    if (m_deferredClipLoadingComplete || m_deferredClipLoadFuture.valid()) {
        return;
    }

    while (m_nextDeferredClipLoadIndex < kDeferredClipLoadOrder.size()) {
        const PlayerAnimationState state = kDeferredClipLoadOrder[m_nextDeferredClipLoadIndex];
        ++m_nextDeferredClipLoadIndex;

        if (!ShouldLoadClipDeferred(state)) {
            continue;
        }

        const AnimationClip clip = m_clips[ToClipIndex(state)];
        m_deferredClipLoadState = state;
        m_deferredClipLoadFuture = std::async(
            std::launch::async,
            [clip]() -> std::unique_ptr<CAnimationData> {
                auto clipAnimationData = std::make_unique<CAnimationData>();
                const aiScene* scene = clipAnimationData->LoadAnimation(clip.fileName, clip.name);
                if (!scene || scene->mNumAnimations == 0) {
                    return nullptr;
                }

                return clipAnimationData;
            });
        return;
    }

    MatchDashFingersToWalk();
    m_deferredClipLoadingComplete = true;
}

void PlayerAnimationComponent::UpdateDeferredClipLoading()
{
    if (m_deferredClipLoadingComplete) {
        return;
    }

    if (!m_deferredClipLoadFuture.valid()) {
        StartNextDeferredClipLoad();
        return;
    }

    if (m_deferredClipLoadFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return;
    }

    const PlayerAnimationState loadedState = m_deferredClipLoadState;
    std::unique_ptr<CAnimationData> clipAnimationData = m_deferredClipLoadFuture.get();
    m_deferredClipLoadState = PlayerAnimationState::Count;

    if (ApplyLoadedClip(loadedState, std::move(clipAnimationData))) {
        ++m_loadedClipCount;
        bool loadedCurrentState = loadedState == m_currentState;

        if (loadedState == PlayerAnimationState::Idle && ShareDashFinFromIdleClip()) {
            ++m_loadedClipCount;
            loadedCurrentState = loadedCurrentState || m_currentState == PlayerAnimationState::DashFin;
        }
        if (loadedState == PlayerAnimationState::Idle && ShareJumpFromIdleClip()) {
            ++m_loadedClipCount;
            loadedCurrentState = loadedCurrentState || m_currentState == PlayerAnimationState::Jump;
        }
        if (loadedState == PlayerAnimationState::Walk && ShareWalkStartFromWalkClip()) {
            ++m_loadedClipCount;
            loadedCurrentState = loadedCurrentState || m_currentState == PlayerAnimationState::WalkStart;
        }
        if (loadedState == PlayerAnimationState::Dash && ShareDashStartFromDashClip()) {
            ++m_loadedClipCount;
            loadedCurrentState = loadedCurrentState || m_currentState == PlayerAnimationState::DashStart;
        }

        if (loadedCurrentState && m_animationMesh && HasClip(m_currentState)) {
            m_animationMesh->SetCurentAnimation(m_clips[ToClipIndex(m_currentState)].animation);
            if (m_animationObject) {
                m_animationObject->ResetFrame(GetAnimationStartFrame(m_currentState));
            }
        }
    }

    StartNextDeferredClipLoad();
}

bool PlayerAnimationComponent::ShouldLoadClipDeferred(PlayerAnimationState state) const
{
    if (state == PlayerAnimationState::Count || HasClip(state)) {
        return false;
    }

    const AnimationClip& clip = m_clips[ToClipIndex(state)];
    if (!ExistsFile(clip.fileName)) {
        return false;
    }

    if (state == PlayerAnimationState::WalkStart
        && clip.fileName == m_clips[ToClipIndex(PlayerAnimationState::Walk)].fileName) {
        return false;
    }

    if (state == PlayerAnimationState::DashFin
        && clip.fileName == m_clips[ToClipIndex(PlayerAnimationState::Idle)].fileName) {
        return false;
    }

    if (state == PlayerAnimationState::DashStart
        && clip.fileName == m_clips[ToClipIndex(PlayerAnimationState::Dash)].fileName) {
        return false;
    }

    // keyframeJump の Jump は待機のクリップを共有する（同じファイルをもう一度読まない）
    if (state == PlayerAnimationState::Jump
        && clip.fileName == m_clips[ToClipIndex(PlayerAnimationState::Idle)].fileName) {
        return false;
    }

    return true;
}

// -----------------------------
//  モデル自身の骨の長さ（ボーンごとの初期位置）を集める。
//  Clip と同じ読み込み設定にして、座標系をそろえる。
// -----------------------------
void PlayerAnimationComponent::CollectModelBoneTranslations()
{
    m_modelBoneTranslations.clear();
    m_modelBoneRotations.clear();
    m_modelBoneNames.clear();
    if (!ExistsFile(m_setup.modelFileName)) {
        return;
    }

    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(m_setup.modelFileName.c_str(), aiProcess_ConvertToLeftHanded);
    if (scene && scene->mRootNode) {
        CollectNodeTranslations(scene->mRootNode, aiMatrix4x4(), m_modelBoneTranslations,
            &m_modelBoneRotations, &m_modelBoneNames);
    }

    // エディタの骨の一覧は、スキンに使われる Mixamo の骨だけにする
    m_modelBoneNames.erase(
        std::remove_if(m_modelBoneNames.begin(), m_modelBoneNames.end(),
            [](const std::string& name) { return name.find("mixamorig:") == std::string::npos; }),
        m_modelBoneNames.end());
}

// -----------------------------
//  自作アニメーションのフォルダから *.clip.txt を全部読む。
// -----------------------------
void PlayerAnimationComponent::LoadCustomClips()
{
    m_customClips.clear();
    m_overlay = OverlayState{};
    m_airLayer.clip = nullptr;   // 読み直すと古いクリップは消えるので、次の更新で探し直す

    std::error_code error;
    const std::filesystem::path directory(m_setup.customClipDirectory);
    if (m_setup.customClipDirectory.empty() || !std::filesystem::is_directory(directory, error)) {
        return;
    }

    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        const std::string fileName = entry.path().filename().string();
        const std::string suffix = ".clip.txt";
        if (!entry.is_regular_file() || fileName.size() <= suffix.size()
            || fileName.compare(fileName.size() - suffix.size(), suffix.size(), suffix) != 0) {
            continue;
        }

        auto clip = std::make_unique<CAnimationClip>();
        if (CAnimationClipIO::Load(entry.path().string(), *clip)) {
            m_customClips.push_back(std::move(clip));
        }
    }

    // 名前順にしておく（エディタの一覧が毎回同じ並びになるように）
    std::sort(m_customClips.begin(), m_customClips.end(),
        [](const auto& a, const auto& b) { return a->m_name < b->m_name; });
}

// -----------------------------
//  自作アニメーションを重ねて1回再生する。
// -----------------------------
bool PlayerAnimationComponent::PlayOverlayClip(const std::string& clipName)
{
    for (const auto& clip : m_customClips) {
        if (clip->m_name != clipName) {
            continue;
        }

        // 同じクリップを続けて再生する時は、重みを保ったまま頭から（ガクッと戻らないように）
        const bool sameClip = (m_overlay.clip == clip.get());
        m_overlay.clip = clip.get();
        m_overlay.time = 0.0f;
        m_overlay.playing = true;
        m_overlay.fadingOut = false;
        m_overlay.manual = false;
        if (!sameClip) {
            m_overlay.weight = (clip->m_fadeInSeconds > 0.0f) ? 0.0f : 1.0f;
        }
        return true;
    }
    return false;
}

void PlayerAnimationComponent::StopOverlayClip()
{
    m_overlay = OverlayState{};
}

std::string PlayerAnimationComponent::GetOverlayClipName() const
{
    return m_overlay.clip ? m_overlay.clip->m_name : std::string();
}

// -----------------------------
//  重ね再生の時間と重みを進める。
// -----------------------------
void PlayerAnimationComponent::UpdateOverlay(float deltaSeconds)
{
    if (!m_overlay.clip || m_overlay.manual) {
        return;
    }

    const CAnimationClip& clip = *m_overlay.clip;
    const float duration = std::max(0.01f, clip.m_duration);

    if (m_overlay.playing) {
        m_overlay.time += deltaSeconds;
        if (clip.m_loop) {
            m_overlay.time = std::fmod(m_overlay.time, duration);
        }
        else if (m_overlay.time >= duration) {
            m_overlay.time = duration;
            m_overlay.playing = false;
            m_overlay.fadingOut = true;
        }
    }

    // 終わりが近づいたらフェードアウトを始める（最後のポーズで止まって見えないように）
    if (!clip.m_loop && m_overlay.playing && clip.m_fadeOutSeconds > 0.0f
        && m_overlay.time >= duration - clip.m_fadeOutSeconds) {
        m_overlay.fadingOut = true;
    }

    if (m_overlay.fadingOut) {
        const float step = (clip.m_fadeOutSeconds > 0.0f) ? deltaSeconds / clip.m_fadeOutSeconds : 1.0f;
        m_overlay.weight = std::max(0.0f, m_overlay.weight - step);
        if (m_overlay.weight <= 0.0f && !m_overlay.playing) {
            m_overlay = OverlayState{};
        }
    }
    else {
        const float step = (clip.m_fadeInSeconds > 0.0f) ? deltaSeconds / clip.m_fadeInSeconds : 1.0f;
        m_overlay.weight = std::min(1.0f, m_overlay.weight + step);
    }
}

// -----------------------------
//  重ね再生中の自作クリップで、ボーンのローカル姿勢を書き換える。
//  Additive: 今の姿勢（Mixamo）にずらし量を足す / Override: 初期姿勢＋ずらし量に置き換える。
//  どちらも最後に重みで元の姿勢と混ぜるので、フェードイン・アウトが滑らかになる。
// -----------------------------
void PlayerAnimationComponent::ApplyOverlayToPose(std::unordered_map<std::string, SRTQ>& localPose) const
{
    // 0) 横・斜めへ動く時の腰のひねり（自作クリップはこの上に重ねる）
    ApplyStrafeTwist(localPose);
    // 0.5) ふだんの移動・走りの前のめりと腕の振り（小走りのクリップを、走りではもっと前のめり・腕を大きく）
    ApplyLocomotionStyle(localPose);

    // 1) ジャンプの空中の姿勢（空中の状態で進む）
    if (m_airLayer.clip && m_airLayer.weight > 0.0f) {
        ApplyClipLayer(localPose, *m_airLayer.clip,
            m_airLayer.phase * m_airLayer.clip->m_duration, m_airLayer.weight);
    }

    // 2) 建築・編集の構え（Hold: 腕は待機の1コマ目を土台にするので、走っても構えを崩さない）
    if (m_buildLayer.buildWeight > 0.0f) {
        if (const CAnimationClip* stance = FindCustomClip(m_setup.buildStanceClipName)) {
            ApplyClipLayer(localPose, *stance, 0.0f, m_buildLayer.buildWeight);
        }
    }
    if (m_buildLayer.editWeight > 0.0f) {
        if (const CAnimationClip* stance = FindCustomClip(m_setup.editStanceClipName)) {
            ApplyClipLayer(localPose, *stance, 0.0f, m_buildLayer.editWeight);
        }
    }

    // 3) 1回だけ重ねる動き（建築の持ち替え・置く・編集の突き・着地の沈み込み・エディタのプレビュー）
    if (m_overlay.clip && m_overlay.weight > 0.0f) {
        ApplyClipLayer(localPose, *m_overlay.clip, m_overlay.time, m_overlay.weight);
    }
}

// -----------------------------
//  自作クリップ1本を、指定の時刻・効き具合でローカル姿勢に重ねる。
// -----------------------------
void PlayerAnimationComponent::ApplyClipLayer(std::unordered_map<std::string, SRTQ>& localPose,
    const CAnimationClip& clip, float time, float layerWeight) const
{
    const float weight = std::clamp(layerWeight, 0.0f, 1.0f);
    if (weight <= 0.0f) {
        return;
    }
    const bool hold = clip.m_blendMode == CAnimationClip::BlendMode::Hold;
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    // Hold: 腕（肩・腕・手・指）だけ待機の1コマ目を土台にする。胴体などは Additive（走る時の前傾は残す）
    const auto isArmChain = [](const std::string& name) {
        return name.find("Shoulder") != std::string::npos || name.find("Arm") != std::string::npos
            || name.find("Hand") != std::string::npos;
    };

    for (int joint = 0; joint < clip.GetJointCount(); ++joint) {
        if (!clip.JointHasKeys(joint)) {
            continue;
        }

        // 「腰」(Waist): 実際の骨ではなく、上半身の傾き。角度を背骨3本へ等分して足す（脚は動かさない）。
        //  X マイナスで前のめり / プラスで後ろへ反る（9/28 依頼者指定）。重ね方の設定に関わらず今の姿勢に足す。
        if (clip.GetJointName(joint) == kWaistJointName) {
            const SRT waist = clip.EvaluateJoint(time, joint);
            const Quaternion share = Quaternion::CreateFromYawPitchRoll(
                waist.rot.y * kDegToRad / 3.0f, waist.rot.x * kDegToRad / 3.0f, waist.rot.z * kDegToRad / 3.0f);
            for (const char* spine : { "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2" }) {
                const auto spineIt = localPose.find(spine);
                if (spineIt != localPose.end()) {
                    spineIt->second.quat = Quaternion::Slerp(spineIt->second.quat, share * spineIt->second.quat, weight);
                }
            }
            continue;
        }

        const auto it = localPose.find(clip.GetJointName(joint));
        if (it == localPose.end()) {
            continue;
        }

        const SRT offset = clip.EvaluateJoint(time, joint);
        const Quaternion offsetRotation = Quaternion::CreateFromYawPitchRoll(
            offset.rot.y * kDegToRad, offset.rot.x * kDegToRad, offset.rot.z * kDegToRad);

        SRTQ& pose = it->second;
        Quaternion baseRotation = pose.quat;
        Vector3 targetScale = pose.scale * offset.scale;
        const bool holdJoint = hold && isArmChain(it->first);
        const bool additive = clip.m_blendMode == CAnimationClip::BlendMode::Additive || (hold && !holdJoint);
        if (holdJoint) {
            if (const Quaternion* idle = FindIdleKeyRotation(it->first)) {
                baseRotation = *idle;
            }
        }
        else if (!additive) {
            // Override: 骨の初期回転（Tポーズ）を基準にする
            const auto bind = m_modelBoneRotations.find(it->first);
            if (bind != m_modelBoneRotations.end()) {
                baseRotation = Quaternion(bind->second[0], bind->second[1], bind->second[2], bind->second[3]);
            }
            targetScale = offset.scale;
        }

        // ずらし回転は骨のローカル軸で先にかける（SimpleMath は a*b = a のあとに b）
        const Quaternion targetRotation = offsetRotation * baseRotation;
        const Vector3 targetPosition = pose.pos + offset.pos;

        pose.quat = Quaternion::Slerp(pose.quat, targetRotation, weight);
        pose.pos = Vector3::Lerp(pose.pos, targetPosition, weight);
        pose.scale = Vector3::Lerp(pose.scale, targetScale, weight);
    }
}

// -----------------------------
//  名前で自作クリップを探す（無ければ nullptr）。
// -----------------------------
CAnimationClip* PlayerAnimationComponent::FindCustomClip(const std::string& clipName) const
{
    for (const auto& clip : m_customClips) {
        if (clip->m_name == clipName) {
            return clip.get();
        }
    }
    return nullptr;
}

// -----------------------------
//  ジャンプの空中の姿勢（JumpAir）の進み具合と効き具合を、空中の状態から決める。
//  進み具合: 0=踏み切り(足は伸びたまま) → 0.5=頂点(いちばん曲げる) → 1=着地の直前(伸びきる)
//   上昇中: 上向きの速さが踏み切りの速さからどれだけ落ちたか。
//   下降中: 踏み切った高さへ着地するまでの残り時間（頂点から落ち始めた時を 0.5 とする）。
//           踏み切った高さより下まで落ちた時（段差から落ちた時など）は、いつ着地してもいいように伸ばす。
// -----------------------------
void PlayerAnimationComponent::UpdateAirLayer(float deltaSeconds)
{
    m_airLayer.clip = m_setup.keyframeJump ? FindCustomClip(m_setup.jumpAirClipName) : nullptr;

    const bool inJump = m_setup.keyframeJump && m_currentState == PlayerAnimationState::Jump;
    const float fadeSeconds = inJump ? m_setup.jumpAirFadeInSeconds : m_setup.jumpAirFadeOutSeconds;
    const float step = (fadeSeconds > 0.0f) ? deltaSeconds / fadeSeconds : 1.0f;
    m_airLayer.weight = std::clamp(m_airLayer.weight + (inJump ? step : -step), 0.0f, 1.0f);

    if (!inJump || !m_groundCollisionComponent || !m_controllerComponent) {
        return;
    }

    // 足場から落ちた時は着地の高さが分からないので、落ちている姿勢のまま（着地で JumpLand を重ねる）
    if (m_airLayer.fromLedge) {
        return;
    }

    const float jumpVelocity = m_controllerComponent->GetJumpVelocity();
    const float gravity = m_groundCollisionComponent->GetGravity();
    const float verticalVelocity = m_groundCollisionComponent->GetVerticalVelocity();
    if (jumpVelocity <= 1.0f || gravity <= 1.0f) {
        m_airLayer.phase = 0.5f;
        return;
    }

    float phase = 0.5f;
    if (verticalVelocity > 0.0f) {
        phase = 0.5f * (1.0f - std::clamp(verticalVelocity / jumpVelocity, 0.0f, 1.0f));
    }
    else {
        const GameObject* owner = GetGameObject();
        const float height = owner ? owner->GetTransform().GetPosition().y - m_airLayer.takeoffY : 0.0f;
        if (height <= 0.0f) {
            phase = 1.0f;
        }
        else {
            const float downSpeed = -verticalVelocity;
            // height = downSpeed * t + gravity * t^2 / 2 を t について解く
            const float timeToLand = (-downSpeed + std::sqrt(downSpeed * downSpeed + 2.0f * gravity * height)) / gravity;
            const float fallTimeFromApex = jumpVelocity / gravity;
            phase = 1.0f - 0.5f * std::clamp(timeToLand / fallTimeFromApex, 0.0f, 1.0f);
        }
    }

    // 下降中に上昇側へ戻らないよう、進み具合は前へだけ進める（頂点付近の細かい揺れを消す）
    m_airLayer.phase = std::max(m_airLayer.phase, std::clamp(phase, 0.0f, 1.0f));
}

// -----------------------------
//  待機(Idle)の1コマ目の骨の回転。Hold のクリップの腕の土台（pose_ybot.py のずらし量の基準と同じ）。
// -----------------------------
const Quaternion* PlayerAnimationComponent::FindIdleKeyRotation(const std::string& boneName) const
{
    if (m_idleKeyRotations.empty()) {
        const aiAnimation* idle = m_clips[ToClipIndex(PlayerAnimationState::Idle)].animation;
        if (!idle) {
            return nullptr;
        }
        for (unsigned int c = 0; c < idle->mNumChannels; ++c) {
            const aiNodeAnim* channel = idle->mChannels[c];
            if (!channel || channel->mNumRotationKeys == 0) {
                continue;
            }
            const aiQuaternion& q = channel->mRotationKeys[0].mValue;
            m_idleKeyRotations[channel->mNodeName.C_Str()] = Quaternion(q.x, q.y, q.z, q.w);
        }
    }
    const auto it = m_idleKeyRotations.find(boneName);
    return (it != m_idleKeyRotations.end()) ? &it->second : nullptr;
}

// -----------------------------
//  建築・編集の構えを決める（GameScene が毎フレーム呼ぶ）。
// -----------------------------
void PlayerAnimationComponent::SetBuildPose(PlayerBuildPose pose)
{
    if (pose == m_buildLayer.pose) {
        return;
    }
    const PlayerBuildPose previous = m_buildLayer.pose;
    m_buildLayer.pose = pose;
    // 建築モードに入った瞬間: 設計図を右の顔の横へ掲げてから構える（持ち物をしまっている間は出さない）
    if (previous == PlayerBuildPose::None && pose != PlayerBuildPose::None && !m_buildLayer.suppressed) {
        PlayOverlayClip(m_setup.buildEquipClipName);
    }
    // 建築モードをやめた: 持ち替えの途中なら止める（構えは UpdateBuildLayer でフェードアウト）
    if (pose == PlayerBuildPose::None && m_overlay.clip
        && m_overlay.clip->m_blendMode == CAnimationClip::BlendMode::Hold) {
        m_overlay.fadingOut = true;
        m_overlay.playing = false;
    }
}

// -----------------------------
//  構えの重みを進める。ダッシュ中・よじ登り中は持ち物をしまい、やめたら設計図が低い所から戻る。
// -----------------------------
void PlayerAnimationComponent::UpdateBuildLayer(float deltaSeconds)
{
    const bool suppressed = m_currentState == PlayerAnimationState::DashStart
        || m_currentState == PlayerAnimationState::Dash
        || m_currentState == PlayerAnimationState::Climb;
    if (m_buildLayer.suppressed && !suppressed && m_buildLayer.pose != PlayerBuildPose::None) {
        PlayOverlayClip(m_setup.buildReturnClipName);
    }
    m_buildLayer.suppressed = suppressed;

    const bool holding = m_buildLayer.pose != PlayerBuildPose::None && !suppressed;
    const bool editing = m_buildLayer.pose == PlayerBuildPose::Edit && !suppressed;
    const auto step = [deltaSeconds](float& weight, bool on, const CAnimationClip* clip) {
        const float seconds = clip ? (on ? clip->m_fadeInSeconds : clip->m_fadeOutSeconds) : 0.1f;
        const float delta = (seconds > 0.0f) ? deltaSeconds / seconds : 1.0f;
        weight = std::clamp(weight + (on ? delta : -delta), 0.0f, 1.0f);
    };
    const CAnimationClip* buildStance = FindCustomClip(m_setup.buildStanceClipName);
    const CAnimationClip* editStance = FindCustomClip(m_setup.editStanceClipName);
    // ダッシュ・よじ登りに入った時は、持ち物が消えるのに合わせてすぐ腕を戻す
    if (suppressed) {
        m_buildLayer.buildWeight = std::max(0.0f, m_buildLayer.buildWeight - deltaSeconds / 0.08f);
        m_buildLayer.editWeight = std::max(0.0f, m_buildLayer.editWeight - deltaSeconds / 0.08f);
        return;
    }
    step(m_buildLayer.buildWeight, holding && buildStance != nullptr, buildStance);
    step(m_buildLayer.editWeight, editing && editStance != nullptr, editStance);
}

// -----------------------------
//  設計図（左手）と鉛筆（右手）を手の骨に合わせて描く。
//  手の枠: x = 小指の付け根 → 人差し指の付け根 / y = 指の向き / z = 手のひらの法線（build_poses.py の PROPS と同じ）。
// -----------------------------
void PlayerAnimationComponent::DrawBuildProps(const Matrix4x4& worldMatrix)
{
    if (!m_setup.drawBuildProps || !AreBuildPropsVisible() || !m_animationMesh) {
        return;
    }
    if (!m_propBox) {
        m_propBox = std::make_unique<Box>(1.0f, 1.0f, 1.0f);
    }

    struct HandFrame
    {
        Vector3 origin;
        Vector3 knuckle;
        Vector3 finger;
        Vector3 palm;
        float cm = 0.0f;
    };
    const auto makeFrame = [this, &worldMatrix](const char* side, HandFrame& out) {
        const std::string prefix = std::string("mixamorig:") + side + "Hand";
        Matrix4x4 hand, index, pinky, middle;
        if (!m_animationMesh->GetBoneModelMatrix(prefix, hand)
            || !m_animationMesh->GetBoneModelMatrix(prefix + "Index1", index)
            || !m_animationMesh->GetBoneModelMatrix(prefix + "Pinky1", pinky)
            || !m_animationMesh->GetBoneModelMatrix(prefix + "Middle1", middle)) {
            return false;
        }
        const Vector3 h = Vector3::Transform(hand.Translation(), worldMatrix);
        const Vector3 i = Vector3::Transform(index.Translation(), worldMatrix);
        const Vector3 p = Vector3::Transform(pinky.Translation(), worldMatrix);
        const Vector3 m = Vector3::Transform(middle.Translation(), worldMatrix);
        Vector3 finger = m - h;
        const float length = finger.Length();
        if (length < 1e-5f) {
            return false;
        }
        finger /= length;
        Vector3 knuckle = i - p;
        knuckle -= finger * knuckle.Dot(finger);
        if (knuckle.LengthSquared() < 1e-10f) {
            return false;
        }
        knuckle.Normalize();
        out.origin = h;
        out.finger = finger;
        out.knuckle = knuckle;
        out.palm = finger.Cross(knuckle);
        out.palm.Normalize();
        // Y Bot の手首 → 中指の付け根は 10.16cm（Blender で計測）。これで 1cm の長さを決める
        out.cm = length / 10.16f;
        return true;
    };
    // 手の枠の中の箱（中心 offset・大きさ size は cm。x/y/z = knuckle/finger/palm）
    const auto drawBox = [this](const HandFrame& f, const Vector3& offset, const Vector3& size, const Color& color) {
        const Vector3 center = f.origin + f.knuckle * (offset.x * f.cm) + f.finger * (offset.y * f.cm) + f.palm * (offset.z * f.cm);
        const Matrix4x4 rotation(
            f.knuckle.x, f.knuckle.y, f.knuckle.z, 0.0f,
            f.finger.x, f.finger.y, f.finger.z, 0.0f,
            f.palm.x, f.palm.y, f.palm.z, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f);
        m_propBox->SetSize(std::max(0.01f, size.x * f.cm), std::max(0.01f, size.y * f.cm), std::max(0.01f, size.z * f.cm));
        m_propBox->Draw(rotation * Matrix4x4::CreateTranslation(center), color);
    };

    // 設計図: 左手のひらの上に載せる（板の中心を手のひらに置き、両手の間へはみ出さないように少し外側へ）。
    //  9/30 依頼者指摘「両手の間にある」で、中心を小指側 21cm → 人差し指側 3cm へ、大きさを 36x26 → 30x22 へ。
    //  9/30 依頼者指摘「手のひらの下にある」: ゲーム(左手系)では palm(= finger × knuckle) の + 側が手の甲なので、
    //  - 側（手のひら側）へ置く。Blender(右手系)の build_poses.py では同じ位置が +4.5 になる。
    //  指は板の下でまっすぐ支える（BuildStance の左手の指の曲げは -15°。曲げると指先が板を突き抜ける）。
    HandFrame left;
    if (makeFrame("Left", left)) {
        const Vector3 board(3.0f, 7.0f, -4.5f);
        drawBox(left, board, Vector3(30.0f, 22.0f, 0.6f), Color(0.16f, 0.42f, 0.92f, 1.0f));
        const Color line(0.85f, 0.93f, 1.0f, 1.0f);
        drawBox(left, board, Vector3(27.0f, 0.5f, 0.8f), line);                                    // 横の線（中央）
        drawBox(left, board + Vector3(0.0f, 5.5f, 0.0f), Vector3(27.0f, 0.5f, 0.8f), line);
        drawBox(left, board + Vector3(0.0f, -5.5f, 0.0f), Vector3(27.0f, 0.5f, 0.8f), line);
        drawBox(left, board + Vector3(-7.0f, 0.0f, 0.0f), Vector3(0.5f, 19.0f, 0.8f), line);       // 縦の線
        drawBox(left, board + Vector3(7.0f, 0.0f, 0.0f), Vector3(0.5f, 19.0f, 0.8f), line);
    }
    // 鉛筆: 右の握りこぶしを縦に貫く（先は人差し指の側）
    HandFrame right;
    if (makeFrame("Right", right)) {
        drawBox(right, Vector3(4.0f, 6.0f, 0.0f), Vector3(16.0f, 1.3f, 1.3f), Color(1.0f, 0.82f, 0.1f, 1.0f));
        drawBox(right, Vector3(12.8f, 6.0f, 0.0f), Vector3(1.6f, 0.8f, 0.8f), Color(0.25f, 0.2f, 0.15f, 1.0f));   // 芯
        drawBox(right, Vector3(-4.6f, 6.0f, 0.0f), Vector3(1.4f, 1.45f, 1.45f), Color(0.95f, 0.45f, 0.55f, 1.0f)); // 消しゴム
    }
}

// -----------------------------
//  ジャンプ（keyframeJump）で、待機のクリップを空中の土台として共有する。
// -----------------------------
bool PlayerAnimationComponent::ShareJumpFromIdleClip()
{
    AnimationClip& idleClip = m_clips[ToClipIndex(PlayerAnimationState::Idle)];
    AnimationClip& jumpClip = m_clips[ToClipIndex(PlayerAnimationState::Jump)];
    if (!m_setup.keyframeJump || jumpClip.animation || !idleClip.animation
        || jumpClip.fileName != idleClip.fileName) {
        return false;
    }

    jumpClip.animation = idleClip.animation;
    jumpClip.durationSeconds = CalculateDurationSeconds(jumpClip.animation, jumpClip.fallbackDurationSeconds);
    return true;
}

// -----------------------------
//  Setup の色でモデルのマテリアル色を上書きする。
// -----------------------------
void PlayerAnimationComponent::ApplyModelColorOverride()
{
    if (!m_setup.overrideModelColors || !m_animationMesh) {
        return;
    }

    const size_t count = m_animationMesh->GetMaterialCount();
    if (count == 0) {
        return;
    }

    // 元の色の明るさで体/関節を分ける。いちばん暗いマテリアルを関節、それ以外を体にする。
    auto luminance = [](const Color& c) { return 0.299f * c.x + 0.587f * c.y + 0.114f * c.z; };
    size_t darkest = 0;
    for (size_t i = 1; i < count; ++i) {
        if (luminance(m_animationMesh->GetMaterialDiffuse(i)) < luminance(m_animationMesh->GetMaterialDiffuse(darkest))) {
            darkest = i;
        }
    }

    for (size_t i = 0; i < count; ++i) {
        const auto& rgb = (count > 1 && i == darkest) ? m_setup.jointColor : m_setup.bodyColor;
        const float alpha = m_animationMesh->GetMaterialDiffuse(i).w;
        m_animationMesh->SetMaterialDiffuse(i, Color(
            std::clamp(rgb[0], 0.0f, 1.0f),
            std::clamp(rgb[1], 0.0f, 1.0f),
            std::clamp(rgb[2], 0.0f, 1.0f),
            alpha));
    }
}

// -----------------------------
//  Validate that the model has skinning weights.
// -----------------------------
bool PlayerAnimationComponent::ValidateSkinWeights()
{
    m_skinnedVertexCount = 0;

    if (!m_animationMesh) {
        return false;
    }

    for (const auto& vertex : m_animationMesh->GetVertices()) {
        for (int i = 0; i < 4; ++i) {
            if (vertex.BoneIndex[i] >= 0 && vertex.BoneWeight[i] > 0.0f) {
                ++m_skinnedVertexCount;
                break;
            }
        }
    }

    return m_skinnedVertexCount > 0;
}

// -----------------------------
//  モデルとクリップの取っておき（ロード時間の短縮）。
// -----------------------------
std::string PlayerAnimationComponent::MakeSharedResourceSignature() const
{
    // 読み込み結果を変える設定（ファイル名・骨の長さを合わせるか・クリップの長さの決め方）が同じ時だけ使い回す。
    std::string signature = m_setup.modelFileName + "|" + m_setup.textureDirectory
        + "|" + (m_setup.retargetClipsToModel ? "1" : "0")
        + "|" + std::to_string(m_setup.jumpStartFrame) + "|" + std::to_string(m_setup.animationFrameRate);
    for (const AnimationClip& clip : m_clips) {
        signature += "|" + clip.fileName + "#" + std::to_string(clip.fallbackDurationSeconds)
            + "#" + std::to_string(clip.maxDurationSeconds);
    }
    return signature;
}

void PlayerAnimationComponent::StashSharedResources()
{
    if (!m_animationReady || !m_animationMesh) {
        return;
    }
    SharedPlayerAnimationCache& cache = GetSharedPlayerAnimationCache();
    cache.signature = MakeSharedResourceSignature();
    // 前のステージの描き方の差し込み口(this を持っている)は外しておく。
    m_animationMesh->SetLocalPoseModifier(nullptr);
    cache.mesh = std::move(m_animationMesh);
    cache.clipAnimations.clear();
    cache.clipDurations.clear();
    for (std::size_t i = 0; i < m_clips.size(); ++i) {
        cache.animationData[i] = std::move(m_animationData[i]);
        cache.clipAnimations.push_back(m_clips[i].animation);
        cache.clipDurations.push_back(m_clips[i].durationSeconds);
    }
    cache.loadedClipCount = m_loadedClipCount;
    cache.boneTranslations = m_modelBoneTranslations;
    cache.boneRotations = m_modelBoneRotations;
    cache.boneNames = m_modelBoneNames;
}

bool PlayerAnimationComponent::TryRestoreSharedResources()
{
    SharedPlayerAnimationCache& cache = GetSharedPlayerAnimationCache();
    if (!cache.mesh || cache.signature != MakeSharedResourceSignature()
        || cache.clipAnimations.size() != m_clips.size()) {
        return false;
    }
    m_animationMesh = std::move(cache.mesh);
    for (std::size_t i = 0; i < m_clips.size(); ++i) {
        m_animationData[i] = std::move(cache.animationData[i]);
        m_clips[i].animation = cache.clipAnimations[i];
        m_clips[i].durationSeconds = cache.clipDurations[i];
    }
    m_loadedClipCount = cache.loadedClipCount;
    m_modelBoneTranslations = cache.boneTranslations;
    m_modelBoneRotations = cache.boneRotations;
    m_modelBoneNames = cache.boneNames;
    cache = SharedPlayerAnimationCache{};

    if (!ValidateSkinWeights()) {
        m_animationMesh.reset();
        return false;
    }
    ApplyModelColorOverride();
    // 自作クリップは小さく、エディタで書き換わることもあるので毎回読み直す。
    LoadCustomClips();
    m_animationMesh->SetLocalPoseModifier(
        [this](std::unordered_map<std::string, SRTQ>& localPose) { ApplyOverlayToPose(localPose); });
    m_animationObject = std::make_unique<CAnimationObject>();
    m_animationObject->SetAnimationMesh(m_animationMesh.get());
    m_animationObject->Init();

    // 前のステージで読み終わっていなかったクリップがあれば、続きを読む。
    m_deferredClipLoadingComplete = false;
    m_nextDeferredClipLoadIndex = 0;
    StartNextDeferredClipLoad();
    return true;
}

void PlayerAnimationComponent::ReleaseSharedResources()
{
    GetSharedPlayerAnimationCache() = SharedPlayerAnimationCache{};
}

namespace {
// 移動のアニメの組(2026-12-11 依頼者「UE の素材から作ったアニメを差し替える。比べられるように」)。
//  速さ = クリップが1倍で進む速さ(キャラの倍率あたり)。台本の FOOT_TRACK で、着いた足が滑らない値を測って決める。
//  0 番は PlayerAnimationSetupDesc の初めの値と同じにする。
struct MoveClipSet
{
    const char8_t* name;
    const char* walkFile;
    const char* backFile;
    float forwardSpeedPerScale;
    float backSpeedPerScale;
    // 前のクリップの直し(UE 小走りの見た目へ寄せる。PlayerAnimationSetupDesc::walkClipLeanOffset / walkClipSwingScale)。
    //  台本の ASSERT_ARM_SWING の記録(体の傾き・肩の振れ幅)を UE 小走りと比べて決めた(2026-12-11)。
    float walkLeanOffset;
    float walkSwingScale;
};
const MoveClipSet kMoveClipSets[] = {
    { u8"Mixamo 小走り", "assets/model/player/animation/mixamo/Anim_Dash.fbx",
      "assets/model/player/animation/mixamo/Anim_WalkBack.fbx", 5.0f, 1.3f, -20.0f, 0.9f },
    // 歩きは足を低く運ぶ別の動きなので直さない(比べる用)。
    { u8"Mixamo 歩き", "assets/model/player/animation/mixamo/Anim_Walk.fbx",
      "assets/model/player/animation/mixamo/Anim_WalkBack.fbx", 1.7f, 1.3f, 0.0f, 1.0f },
    // 11/17〜12/10 の作り(UE の MF_Unarmed_Jog_Fwd / Bwd を写した物)。比べる用・開発用のビルドだけ。直しの基準なので直さない。
    { u8"UE 小走り(元・比べる用)", "assets/model/player/animation/ue_retarget/Anim_Jog_Fwd.fbx",
      "assets/model/player/animation/ue_retarget/Anim_Jog_Bwd.fbx", 5.0f, 5.7f, 0.0f, 1.0f },
};
constexpr int kMoveClipSetCount = static_cast<int>(sizeof(kMoveClipSets) / sizeof(kMoveClipSets[0]));
constexpr int kMoveClipSetUE = 2;
}

int PlayerAnimationComponent::GetMoveClipSetCount()
{
    return kMoveClipSetCount;
}

const char* PlayerAnimationComponent::GetMoveClipSetName(int set)
{
    set = std::clamp(set, 0, kMoveClipSetCount - 1);
    return reinterpret_cast<const char*>(kMoveClipSets[set].name);
}

bool PlayerAnimationComponent::IsMoveClipSetAvailable(int set)
{
    if (set < 0 || set >= kMoveClipSetCount) {
        return false;
    }
#if !GAME_ENABLE_DEBUG_UI
    // 提出・企業へ送る Release では UE の組を使わない(ue_retarget のフォルダを外しても動くように)。
    if (set == kMoveClipSetUE) {
        return false;
    }
#endif
    return true;
}

void PlayerAnimationComponent::ApplyMoveClipSet(PlayerAnimationSetupDesc& setup, int set)
{
    if (!IsMoveClipSetAvailable(set)) {
        set = 0;
    }
    const MoveClipSet& s = kMoveClipSets[set];
    setup.moveClipSet = set;
    setup.walkAnimationFileName = s.walkFile;
    setup.walkBackAnimationFileName = s.backFile;
    setup.forwardClipSpeedPerScale = s.forwardSpeedPerScale;
    setup.backClipSpeedPerScale = s.backSpeedPerScale;
    setup.walkClipLeanOffset = s.walkLeanOffset;
    setup.walkClipSwingScale = s.walkSwingScale;
}

void PlayerAnimationComponent::SetMoveClipSet(int set)
{
    PlayerAnimationSetupDesc setup = m_setup;
    ApplyMoveClipSet(setup, set);
    if (setup.moveClipSet == m_setup.moveClipSet
        && setup.walkAnimationFileName == m_setup.walkAnimationFileName
        && setup.walkBackAnimationFileName == m_setup.walkBackAnimationFileName) {
        return;
    }
    SetAnimationSetup(setup);
}

void PlayerAnimationComponent::PrefetchSharedResources()
{
    const PlayerAnimationSetupDesc defaults;
    if (defaults.enabled && std::filesystem::exists(defaults.modelFileName)) {
        GM31::GE::myAssimp::PrefetchModelData(defaults.modelFileName);
    }
}

// -----------------------------
//  初期化後に設定が入った時、Animationリソースを読み直す。
// -----------------------------
void PlayerAnimationComponent::ReloadAnimationResources()
{
    ResetDeferredClipLoading();
    m_animationReady = false;
    m_loadedClipCount = 0;
    m_skinnedVertexCount = 0;
    m_stateElapsedSeconds = 0.0f;
    // 前のクリップを指したままの物を外す(2026-12-11。移動のアニメの組を遊んでいる途中で切り替えると、
    //  混ぜる元が消したクリップを指したままで落ちていた)。
    m_isBlending = false;
    m_blendFromAnimation = nullptr;
    m_idleKeyRotations.clear();
    m_animationObject.reset();
    m_animationMesh.reset();

    for (auto& animationData : m_animationData) {
        animationData.reset();
    }

    if (!m_setup.enabled) {
        return;
    }

    EnsureSkinningShader();
    m_animationReady = LoadAnimationResources();


    if (m_animationReady && m_animationMesh) {
        m_currentState = SelectPlayableState(m_currentState);
        if (HasClip(m_currentState)) {
            m_animationMesh->SetCurentAnimation(m_clips[ToClipIndex(m_currentState)].animation);
        }
    }
}

#pragma endregion

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  現在の入力と接地状態から次の状態を決める。
// -----------------------------
PlayerAnimationState PlayerAnimationComponent::ResolveNextState() const
{
    if (!m_controllerComponent) {
        return m_scriptedState;   // タイトル画面など、操作の無いキャラは決めた状態で動かす(ふだんは Idle)
    }

    if (m_currentState == PlayerAnimationState::Climb) {
        return IsOneShotFinished(PlayerAnimationState::Climb)
            ? ResolveLocomotionState()
            : PlayerAnimationState::Climb;
    }

    if (m_controllerComponent->IsClimbRequested()) {
        return PlayerAnimationState::Climb;
    }

    if (m_currentState == PlayerAnimationState::Jump) {
        const bool grounded = !m_groundCollisionComponent || m_groundCollisionComponent->IsGrounded();
        return grounded && m_stateElapsedSeconds >= m_setup.jumpReturnDelaySeconds
            ? ResolveLocomotionState()
            : PlayerAnimationState::Jump;
    }

    if (m_controllerComponent->IsJumpRequested()) {
        return PlayerAnimationState::Jump;
    }

    // ジャンプせずに足場から落ちた時も空中の姿勢へ
    if (m_setup.keyframeJump && m_ungroundedFallSeconds >= m_setup.ledgeFallDelaySeconds) {
        return PlayerAnimationState::Jump;
    }

    // 後ろへ動く間は後ろ歩き。後ろ歩きをやめた時は、歩き始め・止まる時のクリップを挟まずに切り替える
    {
        const PlayerAnimationState locomotionState = ResolveLocomotionState();
        if (locomotionState == PlayerAnimationState::WalkBack) {
            return PlayerAnimationState::WalkBack;
        }
        if (m_currentState == PlayerAnimationState::WalkBack) {
            return locomotionState == PlayerAnimationState::Dash ? SelectDashStartState() : locomotionState;
        }
    }

    if (m_currentState == PlayerAnimationState::DashStart) {
        const PlayerAnimationState locomotionState = ResolveLocomotionState();
        if (locomotionState == PlayerAnimationState::Dash) {
            return IsOneShotFinished(PlayerAnimationState::DashStart)
                ? PlayerAnimationState::Dash
                : PlayerAnimationState::DashStart;
        }
        if (locomotionState == PlayerAnimationState::Walk) {
            // ダッシュからは歩き始めを挟まず、足の運びを揃えてそのまま歩きへ
            return PlayerAnimationState::Walk;
        }
        return SelectDashFinState();
    }

    if (m_currentState == PlayerAnimationState::DashFin) {
        const PlayerAnimationState locomotionState = ResolveLocomotionState();
        if (locomotionState == PlayerAnimationState::Dash) {
            return SelectDashStartState();
        }
        if (locomotionState == PlayerAnimationState::Walk) {
            return SelectWalkStartState();
        }
        return IsOneShotFinished(PlayerAnimationState::DashFin)
            ? PlayerAnimationState::Idle
            : PlayerAnimationState::DashFin;
    }

    if (m_currentState == PlayerAnimationState::WalkStart) {
        const PlayerAnimationState locomotionState = ResolveLocomotionState();
        if (locomotionState == PlayerAnimationState::Dash) {
            return SelectDashStartState();
        }
        if (locomotionState == PlayerAnimationState::Idle) {
            return HasClip(PlayerAnimationState::WalkStop)
                ? PlayerAnimationState::WalkStop
                : PlayerAnimationState::Idle;
        }
        return IsOneShotFinished(PlayerAnimationState::WalkStart)
            ? PlayerAnimationState::Walk
            : PlayerAnimationState::WalkStart;
    }

    if (m_currentState == PlayerAnimationState::WalkStop) {
        const PlayerAnimationState locomotionState = ResolveLocomotionState();
        if (locomotionState == PlayerAnimationState::Dash) {
            return SelectDashStartState();
        }
        if (locomotionState == PlayerAnimationState::Walk) {
            return SelectWalkStartState();
        }
        return IsOneShotFinished(PlayerAnimationState::WalkStop)
            ? PlayerAnimationState::Idle
            : PlayerAnimationState::WalkStop;
    }

    const PlayerAnimationState locomotionState = ResolveLocomotionState();
    if (locomotionState == PlayerAnimationState::Dash) {
        if (m_currentState == PlayerAnimationState::Dash) {
            return PlayerAnimationState::Dash;
        }
        return SelectDashStartState();
    }

    if (locomotionState == PlayerAnimationState::Walk) {
        if (m_currentState == PlayerAnimationState::Idle) {
            return SelectWalkStartState();
        }
        return PlayerAnimationState::Walk;
    }

    if (locomotionState == PlayerAnimationState::Idle) {
        // 止まる時のクリップは前へ歩いている形なので、横へ大きくひねっている時は挟まない
        constexpr float kWalkStopMaxTwistRadians = 25.0f * 3.14159265358979f / 180.0f;
        if (m_currentState == PlayerAnimationState::Walk && std::abs(m_strafeYaw) <= kWalkStopMaxTwistRadians) {
            return HasClip(PlayerAnimationState::WalkStop)
                ? PlayerAnimationState::WalkStop
                : PlayerAnimationState::Idle;
        }
        if (m_currentState == PlayerAnimationState::Dash) {
            return SelectDashFinState();
        }
    }

    return locomotionState;
}

PlayerAnimationState PlayerAnimationComponent::ResolveLocomotionState() const
{
    if (!m_controllerComponent || !m_controllerComponent->IsMoving()) {
        return PlayerAnimationState::Idle;
    }

    // 後ろ寄りへ動く時は後ろ歩き（ダッシュ中も。速さは CalculateFrameStep で合わせる）
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    if (HasClip(PlayerAnimationState::WalkBack)
        && std::abs(m_controllerComponent->GetLocalMoveAngle()) > m_setup.walkBackAngleDegrees * kDegToRad) {
        return PlayerAnimationState::WalkBack;
    }

    return (m_controllerComponent->IsDashing() && !m_dashBlockedByWall)
        ? PlayerAnimationState::Dash
        : PlayerAnimationState::Walk;
}

// -----------------------------
//  1回再生系Animationが終了したか確認する。
// -----------------------------
bool PlayerAnimationComponent::IsOneShotFinished(PlayerAnimationState state) const
{
    const AnimationClip& clip = m_clips[ToClipIndex(state)];
    const float durationSeconds = clip.durationSeconds > 0.0f
        ? clip.durationSeconds
        : clip.fallbackDurationSeconds;

    return durationSeconds <= 0.0f || m_stateElapsedSeconds >= durationSeconds;
}

// -----------------------------
//  指定状態が再生できない時の代替状態を決める。
// -----------------------------
PlayerAnimationState PlayerAnimationComponent::SelectPlayableState(PlayerAnimationState preferredState) const
{
    if (HasClip(preferredState)) {
        return preferredState;
    }

    if (HasClip(PlayerAnimationState::Idle)) {
        return PlayerAnimationState::Idle;
    }

    if (HasClip(PlayerAnimationState::Walk)) {
        return PlayerAnimationState::Walk;
    }

    if (preferredState == PlayerAnimationState::DashStart && HasClip(PlayerAnimationState::Dash)) {
        return PlayerAnimationState::Dash;
    }

    if (preferredState == PlayerAnimationState::DashFin && HasClip(PlayerAnimationState::Idle)) {
        return PlayerAnimationState::Idle;
    }

    if (HasClip(PlayerAnimationState::DashStart)) {
        return PlayerAnimationState::DashStart;
    }

    if (HasClip(PlayerAnimationState::Dash)) {
        return PlayerAnimationState::Dash;
    }

    for (std::size_t i = 0; i < ToClipIndex(PlayerAnimationState::Count); ++i) {
        const PlayerAnimationState state = static_cast<PlayerAnimationState>(i);
        if (HasClip(state)) {
            return state;
        }
    }

    return PlayerAnimationState::Idle;
}

// -----------------------------
//  秒から既存Animation更新用のフレーム進行量へ変換する。
// -----------------------------
bool PlayerAnimationComponent::CanEnterStateBeforeClipReady(PlayerAnimationState state) const
{
    return state == PlayerAnimationState::Jump;
}

float PlayerAnimationComponent::GetAnimationStartFrame(PlayerAnimationState state) const
{
    if (state == PlayerAnimationState::Jump && !m_setup.keyframeJump) {
        return std::max(0.0f, m_setup.jumpStartFrame);
    }

    return 0.0f;
}

PlayerAnimationState PlayerAnimationComponent::SelectDashStartState() const
{
    return HasClip(PlayerAnimationState::DashStart)
        ? PlayerAnimationState::DashStart
        : PlayerAnimationState::Dash;
}

PlayerAnimationState PlayerAnimationComponent::SelectDashFinState() const
{
    return HasClip(PlayerAnimationState::DashFin)
        ? PlayerAnimationState::DashFin
        : PlayerAnimationState::Idle;
}

float PlayerAnimationComponent::CalculateFrameStep(uint64_t deltatime) const
{
    const float deltaSeconds = CalculateDeltaSeconds(deltatime);
    return deltaSeconds * std::max(1.0f, m_setup.animationFrameRate) * std::max(0.0f, GetCurrentPlaybackSpeed());
}

bool PlayerAnimationComponent::GetBoneModelMatrix(const std::string& boneName, Matrix4x4& outMatrix) const
{
    return m_animationMesh && m_animationMesh->GetBoneModelMatrix(boneName, outMatrix);
}

// 骨の世界での位置(描く時と同じ行列)。台本の FOOT_TRACK で足の滑りを測るのに使う。
bool PlayerAnimationComponent::GetBoneWorldPosition(const std::string& boneName, Vector3& outPosition) const
{
    Matrix4x4 bone;
    const GameObject* owner = GetGameObject();
    if (!owner || !GetBoneModelMatrix(boneName, bone)) {
        return false;
    }
    const Matrix4x4 world = Matrix4x4::CreateScale(m_setup.modelScaleMultiplier) * owner->GetTransform().GetWorldMatrix();
    outPosition = Vector3::Transform(bone.Translation(), world);
    return true;
}

void PlayerAnimationComponent::SetKeyInterpolation(bool enabled)
{
    CAnimationMesh::s_InterpolateKeys = enabled;
}

float PlayerAnimationComponent::GetDashStepPhase() const
{
    if (!IsDashLoopState(m_currentState) || !m_animationObject || !HasClip(m_currentState)) {
        return -1.0f;
    }
    // ダッシュの走りのクリップ(2026-12-04 から Mixamo の Running = Anim_Run_Lean)の、足が着くコマ。
    const float step = std::max(1.0f, m_setup.dashClipStepFrames);
    const float frame = m_animationObject->GetCurrentFrame() - m_setup.dashClipFirstContactFrame;
    const float phase = std::fmod(frame, step) / step;
    return (phase < 0.0f) ? phase + 1.0f : phase;
}

float PlayerAnimationComponent::GetCurrentClipFrame() const
{
    return m_animationObject ? m_animationObject->GetCurrentFrame() : -1.0f;
}

float PlayerAnimationComponent::GetCurrentPlaybackSpeed() const
{
    // 足の運びを実際に動いた速さに合わせる（小走り・走り・後ろ）。
    const float matched = CalculateMatchedPlaybackSpeed(m_currentState);
    if (matched > 0.0f) {
        return matched;
    }
    const AnimationClip& clip = m_clips[ToClipIndex(m_currentState)];
    float speed = clip.playbackSpeed;
    // 後ろ歩きのままダッシュした時は、動く速さに合わせて足も速く運ぶ
    if (m_currentState == PlayerAnimationState::WalkBack && m_controllerComponent
        && m_controllerComponent->IsDashing()) {
        speed *= std::max(1.0f, m_controllerComponent->GetDashSpeedMultiplier());
    }
    return speed;
}

// -----------------------------
//  足の運びを動く速さに合わせた再生の速さ（2026-11-17）。
//  再生の速さ = 実際の水平の速さ ÷ クリップが1倍で進む速さ（= 設定の値 × キャラの見た目の倍率）。
//  横へ動く時も同じ前向きのクリップ（腰をひねる）なので、同じ式で足が合う。
// -----------------------------
float PlayerAnimationComponent::CalculateMatchedPlaybackSpeed(PlayerAnimationState state) const
{
    if (!m_setup.matchPlaybackToMoveSpeed) {
        return -1.0f;
    }
    float perScale = 0.0f;
    if (state == PlayerAnimationState::WalkBack) {
        perScale = m_setup.backClipSpeedPerScale;
    }
    else if (IsDashLoopState(state)) {
        perScale = m_setup.dashClipSpeedPerScale;   // ダッシュは走りのクリップ(歩幅が大きい。2026-12-04)
    }
    else if (IsWalkLoopState(state)) {
        perScale = m_setup.forwardClipSpeedPerScale;
    }
    const GameObject* owner = GetGameObject();
    if (perScale <= 0.0f || !owner) {
        return -1.0f;
    }
    const float clipSpeed = perScale * std::max(0.001f, std::abs(owner->GetTransform().GetScale().y));
    if (clipSpeed <= 1.0f) {
        return -1.0f;
    }
    const float lo = std::max(0.0f, m_setup.matchedPlaybackMin);
    const float hi = std::max(lo, m_setup.matchedPlaybackMax);
    return std::clamp(m_actualHorizontalSpeed / clipSpeed, lo, hi);
}

// -----------------------------
//  ふだんの移動・走りの見た目の効き具合を追いつかせる（約0.15秒）。
//  走り: 走りのクリップの間（壁に押し付けて止まっている間は除く）。ふだん: 歩きのクリップの間。
//  後ろ: 後ろ歩きのクリップの間（2026-11-23 から。後ろへダッシュしても後ろ歩きの値）。空中などは 0。
// -----------------------------
void PlayerAnimationComponent::UpdateLocomotionStyle(float deltaSeconds)
{
    m_locomotionDeltaSeconds = deltaSeconds;
    const bool dash = IsDashLoopState(m_currentState) && !m_dashBlockedByWall;
    const bool walk = !dash && (IsWalkLoopState(m_currentState) || IsDashLoopState(m_currentState));
    const bool back = m_currentState == PlayerAnimationState::WalkBack;
    const float follow = 1.0f - std::exp(-deltaSeconds / 0.15f * 3.0f);
    m_locomotionDashWeight += ((dash ? 1.0f : 0.0f) - m_locomotionDashWeight) * follow;
    m_locomotionWalkWeight += ((walk ? 1.0f : 0.0f) - m_locomotionWalkWeight) * follow;
    m_locomotionBackWeight += ((back ? 1.0f : 0.0f) - m_locomotionBackWeight) * follow;
    // 腕の平均の姿勢はクリップごとに決まるので消さない(止まって歩き直すたびに初めから測り直さない)。
}

// -----------------------------
//  前のめりを背骨3本へ等分して足し（X マイナスで前のめり。「腰」の重ねと同じ）、
//  腕の振りを「ならした平均の姿勢」からの振れ幅で広げる・狭める。
// -----------------------------
void PlayerAnimationComponent::ApplyLocomotionStyle(std::unordered_map<std::string, SRTQ>& localPose) const
{
    const float walkW = std::clamp(m_locomotionWalkWeight, 0.0f, 1.0f);
    const float dashW = std::clamp(m_locomotionDashWeight, 0.0f, 1.0f);
    const float backW = std::clamp(m_locomotionBackWeight, 0.0f, 1.0f);
    if (walkW + dashW + backW < 0.001f) {
        return;
    }
    constexpr float kDegToRad = 3.14159265358979f / 180.0f;
    // ふだんの値には、移動のアニメの組ごとの直し(UE 小走りの見た目へ寄せる。2026-12-11)を足す・掛ける。
    const float leanDegrees = walkW * (m_setup.walkLeanDegrees + m_setup.walkClipLeanOffset)
        + dashW * m_setup.dashLeanDegrees + backW * m_setup.backLeanDegrees;
    if (std::abs(leanDegrees) > 0.01f) {
        const Quaternion share = Quaternion::CreateFromYawPitchRoll(0.0f, -leanDegrees * kDegToRad / 3.0f, 0.0f);
        for (const char* spine : { "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2" }) {
            const auto it = localPose.find(spine);
            if (it != localPose.end()) {
                it->second.quat = share * it->second.quat;
            }
        }
    }

    // 腕の振り: 1 = クリップのまま。ならした平均の姿勢から今の姿勢までの回りを、倍率だけ伸ばす（縮める）。
    // 肩（上腕）と肘（前腕）で別の倍率。前腕の回りは上腕から見た回りなので、肩を 0 にしても肘から先は振れる。
    const float shoulderSwing = 1.0f + walkW * (m_setup.walkArmSwingScale * m_setup.walkClipSwingScale - 1.0f) + dashW * (m_setup.dashArmSwingScale - 1.0f)
        + backW * (m_setup.backArmSwingScale - 1.0f);
    const float elbowSwing = 1.0f + walkW * (m_setup.walkElbowSwingScale - 1.0f) + dashW * (m_setup.dashElbowSwingScale - 1.0f)
        + backW * (m_setup.backElbowSwingScale - 1.0f);
    // 肩の倍率は鎖骨(Shoulder)と上腕(Arm)に、肘の倍率は前腕(ForeArm)に掛ける。
    static const char* const kArmBones[] = {
        "mixamorig:LeftShoulder", "mixamorig:RightShoulder",
        "mixamorig:LeftArm", "mixamorig:RightArm", "mixamorig:LeftForeArm", "mixamorig:RightForeArm" };
    // 平均の姿勢は、歩き・走り・後ろのクリップで別(走りは 2026-12-04 から別。走りのクリップを替えられるように)。
    //  クリップを再生している時だけ足し込む。初めは今までの全部の平均、kArmAverageSeconds 秒から先はその長さの移動平均(2026-11-23)。
    //  前は 0.25 秒で追いつく平均で、後ろ歩き(1歩 約1.4秒)では平均が腕と一緒に揺れ、振りを 0 にしても肩が 7割振れていた。
    constexpr float kArmAverageSeconds = 6.0f;
    const int family = LocomotionLoopFamily(m_currentState);
    const bool learn = family != 0 && !m_isBlending;
    const char* familyKey = "F:";
    if (family == 3 || (family == 0 && backW > walkW + dashW)) {
        familyKey = "B:";
    }
    else if (family == 2 || (family == 0 && dashW > walkW)) {
        familyKey = "D:";
    }
    for (const char* bone : kArmBones) {
        const float swing = (std::strstr(bone, "ForeArm") != nullptr) ? elbowSwing : shoulderSwing;
        const auto it = localPose.find(bone);
        if (it == localPose.end()) {
            continue;
        }
        auto avg = m_locomotionArmAverage.find(std::string(familyKey) + bone);
        if (avg == m_locomotionArmAverage.end()) {
            avg = m_locomotionArmAverage.emplace(std::string(familyKey) + bone, ArmAverage{ it->second.quat, 0.0f }).first;
        }
        else if (learn && m_locomotionDeltaSeconds > 0.0f) {
            ArmAverage& a = avg->second;
            a.seconds = std::min(kArmAverageSeconds, a.seconds + m_locomotionDeltaSeconds);
            a.pose = Quaternion::Slerp(a.pose, it->second.quat, m_locomotionDeltaSeconds / a.seconds);
        }
        // 平均の姿勢が壊れた(長さがほぼ0・数でない)時は、今の姿勢から取り直す
        //  (2026-11-29 依頼者「フリービルドで Play すると abort」。長さ0の回りから軸を作り、DirectX の
        //   CreateFromAxisAngle の「軸が0ではない」の確かめで止まっていた)。
        {
            const float poseLength = avg->second.pose.Length();
            if (!std::isfinite(poseLength) || poseLength < 0.0001f) {
                avg->second = ArmAverage{ it->second.quat, 0.0f };
            }
        }
        if (std::abs(swing - 1.0f) > 0.001f) {
            // 平均 → 今 の回り(delta)を角度で swing 倍にする
            Quaternion inv;
            avg->second.pose.Inverse(inv);
            Quaternion delta = it->second.quat * inv;
            const float deltaLength = delta.Length();
            if (!std::isfinite(deltaLength) || deltaLength < 0.0001f) {
                continue;   // 回りが求まらない(どちらかの姿勢が長さ0)。このフレームは振りを足さない
            }
            delta *= (1.0f / deltaLength);
            if (delta.w < 0.0f) {
                delta = -delta;
            }
            const float angle = 2.0f * std::acos(std::clamp(delta.w, -1.0f, 1.0f));
            // 軸は x・y・z の長さで割る(w から求めると、長さ0の軸でも割れてしまうことがあった)。
            const float axisLength = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
            if (angle > 0.0001f && axisLength > 0.0001f && std::isfinite(axisLength)) {
                const Vector3 axis(delta.x / axisLength, delta.y / axisLength, delta.z / axisLength);
                const Quaternion scaled = Quaternion::CreateFromAxisAngle(axis, angle * swing);
                it->second.quat = scaled * avg->second.pose;
            }
        }
    }
}

float PlayerAnimationComponent::CalculateDeltaSeconds(uint64_t deltatime) const
{
    return std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
}

void PlayerAnimationComponent::UpdateAnimationObject(uint64_t deltatime, float deltaSeconds)
{
    const AnimationClip& currentClip = m_clips[ToClipIndex(m_currentState)];
    const float currentFrameStep = CalculateFrameStep(deltatime);

    if (m_isBlending && m_animationMesh && m_blendFromAnimation) {
        const float blendRate = m_blendDurationSeconds > 0.0f
            ? std::clamp(m_blendElapsedSeconds / m_blendDurationSeconds, 0.0f, 1.0f)
            : 1.0f;

        m_animationMesh->SetFromAnimation(m_blendFromAnimation, m_blendFromLoop, m_blendFromPlaybackSpeed);
        m_animationMesh->SetToAnimation(currentClip.animation, currentClip.loop, currentClip.playbackSpeed);
        m_animationMesh->SetBlendrate(blendRate);
        if ((IsWalkLoopState(m_blendFromState) && IsDashLoopState(m_currentState))
            || (IsDashLoopState(m_blendFromState) && IsWalkLoopState(m_currentState))) {
            const float legMatch = GetLegBlendMatch();
            if (legMatch >= 0.0f) {
                m_minWalkDashLegMatch = std::min(m_minWalkDashLegMatch, legMatch);
            }        }
        m_animationObject->BlendUpdate(currentFrameStep, m_blendFromFrame, m_animationObject->GetCurrentFrame());

        // 前の状態も足を運ぶクリップなら、同じく動く速さに合わせて進める（歩き⇔走りの間で足がずれないように）
        const float fromMatched = CalculateMatchedPlaybackSpeed(m_blendFromState);
        const float fromSpeed = (fromMatched > 0.0f) ? fromMatched : m_blendFromPlaybackSpeed;
        m_blendFromFrame += deltaSeconds * std::max(1.0f, m_setup.animationFrameRate) * std::max(0.0f, fromSpeed);
        m_blendElapsedSeconds += deltaSeconds;
        if (m_blendElapsedSeconds >= m_blendDurationSeconds) {
            m_isBlending = false;
            m_blendFromAnimation = nullptr;
        }
        return;
    }

    m_animationObject->Update(currentFrameStep, currentClip.loop);
}

PlayerAnimationState PlayerAnimationComponent::SelectWalkStartState() const
{
    return HasClip(PlayerAnimationState::WalkStart)
        ? PlayerAnimationState::WalkStart
        : PlayerAnimationState::Walk;
}

#pragma endregion


#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  自作アニメーションの編集ウィンドウ（中身は PlayerAnimationEditor.cpp）。
// -----------------------------
void PlayerAnimationComponent::DrawAnimationEditorWindow(bool inStageEditor, bool refreshPoseWhileFrozen)
{
    if (!m_animationReady) {
        return;
    }
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    m_editor->Draw(inStageEditor);

    // ステージエディタの停止中・一時停止中は OnUpdate が呼ばれないので、
    // プレビューのポーズが見えるよう、時間を進めずに姿勢だけ計算し直す
    if (refreshPoseWhileFrozen && m_overlay.manual && m_animationObject && HasClip(m_currentState)) {
        UpdateAnimationObject(0, 0.0f);
    }
}
#endif

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  編集ウィンドウを開いて、クリップと再生ヘッドを選ぶ（AI 検証の台本 ANIM_EDITOR_OPEN 用）。
// -----------------------------
void PlayerAnimationComponent::OpenAnimationEditor(const std::string& clipName, float time, bool openBodyPartCombo)
{
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    m_editor->RequestOpen(clipName, time, openBodyPartCombo);
}
#endif

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  AI 検証用: 編集ウィンドウの取り消し / やり直しを確かめる（台本 SELFTEST_ANIM_UNDO）。失敗した時は理由を返す。
// -----------------------------
std::string PlayerAnimationComponent::RunAnimationEditorUndoSelfTest()
{
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    return m_editor->RunUndoSelfTest();
}

std::string PlayerAnimationComponent::RunAnimationEditorFrameOpsSelfTest()
{
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    return m_editor->RunFrameOpsSelfTest();
}

void PlayerAnimationComponent::RequestAnimationEditorFrameAction(const std::string& action, float time)
{
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    m_editor->DebugRequestFrameAction(action, time);
}

void PlayerAnimationComponent::SelectAnimationEditorBone(const std::string& boneName)
{
    if (!m_editor) {
        m_editor = std::make_unique<PlayerAnimationEditor>(*this);
    }
    m_editor->DebugSelectBone(boneName);
}
#endif
