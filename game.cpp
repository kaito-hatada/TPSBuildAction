// -----------------------------
//  ゲーム全体の初期化・毎フレームの更新と描画・後片付け(gameinit / gameupdate / gamedraw / gamedispose)。
//  描画(Renderer)・影・空・ImGui・入力・カメラ・音・SceneManager を準備し、今の画面(Scene)を動かす。
// -----------------------------

#include	"game.h"
#include "system/DebugOutputPath.h"
#include "system/LoadProfiler.h"
#include	"Application.h"
#include	"system/renderer.h"
#include	"system/ShadowMap.h"
#include	"system/SkyRenderer.h"
#include	"system/BuildConfig.h"

#if GAME_ENABLE_IMGUI
#include	"system/ImGuiSystem.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include	"system/DebugUI.h"
#endif

#include    "system/CDirectInput.h"
#include    "system/GamepadInput.h"
#include	"system/Scene/SceneManager.h"
#include	"system/CameraManager.h"
#include	"system/Sound/SoundManager.h"
#include	"scene/LoadingScene.h"
#include	"Component/Player/PlayerAnimationComponent.h"
#include	"scene/StageSelection.h"
#include	"system/PresentationMode.h"
#include	"fpscontrol.h"
#include	"system/FrameProfiler.h"
#include	"system/FramePacing.h"

#if GAME_ENABLE_DEBUG_UI
#if GAME_ENABLE_DEBUG_UI
#include	<filesystem>
#include	<wincodec.h>
#include	<ScreenGrab.h>
#include	<wrl/client.h>
#endif
#include	<cstdlib>
#include	<fstream>
#include	<string>
#endif


void gameinit()
{
	LoadProfiler::Mark("before gameinit (window)");
	// レンダラの初期化
	Renderer::Init();
	LoadProfiler::Mark("Renderer::Init");
	// キャラのモデルのファイルを別のスレッドで読み始める(フォント・音・シェーダーの準備と重ねる。2026-12-05)。
	PlayerAnimationComponent::PrefetchSharedResources();
	SoundManager::BeginInitAsync();

	// シャドウマップの初期化(平行光源1枚分)。DirectX初期化直後、シーンより前に行う。
	ShadowMap::Init();
	LoadProfiler::Mark("ShadowMap::Init");

	// 空(グラデーションと太陽)の初期化。
	SkyRenderer::Init();
	LoadProfiler::Mark("SkyRenderer::Init");

	// ImGui本体の初期化(LoadingSceneの描画に必要な最小限)。
	// DebugUIだけでなく、ポーズ画面やメニュー画面でも使用する。
#if GAME_ENABLE_IMGUI
	ImGuiSystem::Init(Renderer::GetDevice(), Renderer::GetDeviceContext());
#endif
	LoadProfiler::Mark("ImGuiSystem::Init");

	// シーンマネージャの初期化、LoadingSceneへ即座に入る。
	// この後に続くDirectInput/CameraManager/SoundManagerの初期化(特にSoundの
	// WAV読み込みが実測で約0.5秒かかる)には実測できる時間がかかるため、その間も
	// 画面が暗転せずLoadingSceneの1フレーム目が表示され続けるよう、ここで先に
	// 1回だけ明示的にPresentしておく(通常のgameloop()開始はこの後になる)。
	SceneManager::Init();
	// 起動直後は StageEditer(SceneView/GameView 同時表示エディタ)を立ち上げる。
	// エディタUIは GameScene のサブモードとして実装しているため、遷移先は GameScene とし、
	// StageSelection にエディタモードフラグを立てておく(既定編集対象はチュートリアル1)。
	// ただし後段の DebugBootScene.txt(AI検証専用フック)が有効な場合は、
	// DebugScript.txt をそのまま流したいのでエディタモードにはしない。
	// 起動してすぐタイトル画面にするか(ロード画面を挟まない)。授業の課題 No.08「起動した最初のシーンがタイトル画面」(2026-12-04 依頼者)。
	bool bootDirectToTitle = false;
#if GAME_ENABLE_DEBUG_UI
	bool startInStageEditor = true;
	LoadingScene::SetNextScene("GameScene");
#else
	// Release(提出・録画用)はタイトルから始める。エディタは開発用なので開かない。
	bool startInStageEditor = false;
	LoadingScene::SetNextScene("TitleScene");
	bootDirectToTitle = true;
#endif

#if GAME_ENABLE_DEBUG_UI
	// DebugBootScene.txtが存在する場合、そこに書かれたScene名から起動する
	// (DebugScript.txtによるGameScene内操作の自動検証を、Title/StageSelectの
	// 手動遷移を経由せず素早く回すためのAI検証専用フック。Releaseでは
	// GAME_ENABLE_DEBUG_UIごとコンパイルから除外されるため本編に影響しない)。
	// TPS_ENABLE_DEBUG_SCRIPT=1の環境変数を明示的に立てた起動時だけ有効にする。
	// これにより、DebugBootScene.txtの消し忘れがあっても、依頼者の通常起動
	// (ダブルクリック/Visual StudioのF5)には一切影響しない。
	{
		char* debugScriptEnv = nullptr;
		std::size_t debugScriptEnvLength = 0;
		// MSVCではgetenvがC4996(非推奨)のため、_dupenv_sを使う。
		const errno_t err = _dupenv_s(&debugScriptEnv, &debugScriptEnvLength, "TPS_ENABLE_DEBUG_SCRIPT");
		const bool debugScriptEnabled = (err == 0 && debugScriptEnv != nullptr && std::string(debugScriptEnv) == "1");
		std::free(debugScriptEnv);

		if (debugScriptEnabled) {
			// DebugScript.txt によるAI自走検証時は、StageEditer エディタUIを挟まず
			// 指定Scene(既定は GameScene)を素直に起動して DebugScript をそのまま流す。
			startInStageEditor = false;

			// 起動する Scene は環境変数 TPS_BOOT_SCENE を先に見る(テストを同時に流す時はファイルを書かない)。
			std::string overrideSceneName = DebugOutput::GetEnv("TPS_BOOT_SCENE");
			if (overrideSceneName.empty()) {
				std::ifstream bootOverrideFile("DebugBootScene.txt");
				if (bootOverrideFile) {
					std::getline(bootOverrideFile, overrideSceneName);
				}
			}
			if (!overrideSceneName.empty()) {
				LoadingScene::SetNextScene(overrideSceneName);
				// タイトル画面を確かめる時も、本番と同じくロード画面を挟まずに始める。
				bootDirectToTitle = (overrideSceneName == "TitleScene");
			}
		}

		// 審査会モード(起動の引数 --shinsa。ShinsaMode.bat から起動する。docs/審査会モード_仕様書.md)。
		// タイトルから始め、エディタは開かない。デバッグ用の窓は出さず、ゲーム中は F2 の審査会パネルだけ使う。
		// 自走検証の時は台本の流れを優先する(台本の PRESENTATION on で入れる)。
		bool shinsaArg = false;
		for (int i = 1; i < __argc; ++i) {
			if (__argv[i] != nullptr && std::string(__argv[i]) == "--shinsa") {
				shinsaArg = true;
			}
		}
		if (shinsaArg && !debugScriptEnabled) {
			PresentationMode::SetActive(true);
			startInStageEditor = false;
			LoadingScene::SetNextScene("TitleScene");
			bootDirectToTitle = true;
			DebugUI::SetAllVisible(false);
			DebugUI::SetInfoWindowVisible(false);
		}
	}
#endif

	if (startInStageEditor) {
		// 手動で開いた時の最初の編集対象はチュートリアル1。エディタの自走検証(TPS_ENABLE_EDITOR_SCRIPT=1)は
		// 通しのチュートリアルを前提にした台本があるので、今までどおり Tutorial で開く(別のステージは DebugStage.txt で選ぶ)。
		StageId firstStage = StageId::Tutorial1;
#if GAME_ENABLE_DEBUG_UI
		char* editorScriptEnv = nullptr;
		std::size_t editorScriptEnvLength = 0;
		const errno_t editorErr = _dupenv_s(&editorScriptEnv, &editorScriptEnvLength, "TPS_ENABLE_EDITOR_SCRIPT");
		if (editorErr == 0 && editorScriptEnv != nullptr && std::string(editorScriptEnv) == "1") {
			firstStage = StageId::Tutorial;
		}
		std::free(editorScriptEnv);
#endif
		StageSelection::EnterStageEditorEditor(firstStage);
	}

	if (!bootDirectToTitle) {
		SceneManager::SetCurrentScene("LoadingScene");
		gamedraw(0);
	}
	LoadProfiler::Mark("first LoadingScene frame");

	// DirectInputの初期化
	CDirectInput::GetInstance().Init(Application::GetHInstance(),
		Application::GetWindow(),
		Application::GetWidth(),
		Application::GetHeight());
	LoadProfiler::Mark("DirectInput");

	// CameraManagerの初期化
	CameraManager::Init();
	LoadProfiler::Mark("CameraManager");

	// SoundManagerの初期化。SceneManagerと同じApplication直下のライフサイクルで
	// 管理し、Scene遷移(LoadingScene経由の再生成含む)をまたいでBGMを継続させる。
	SoundManager::Init();
	LoadProfiler::Mark("SoundManager::Init");

	// タイトル画面は、カメラ・音・入力を初期化した後に始める(TitleScene::OnInit がカメラと BGM を使う)。
	if (bootDirectToTitle) {
		SceneManager::SetCurrentScene("TitleScene");
	}
	LoadProfiler::Report("gameinit");

}

void gameupdate(uint64_t deltatime)
{
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Input);
	CDirectInput::GetInstance().GetKeyBuffer();		// キーボードの状態を取得
	CDirectInput::GetInstance().GetMouseState();	// マウスの状態を取得
	GamepadInput::GetInstance().Update();			// コントローラー(XInput)の状態を取得
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Input);

#if GAME_ENABLE_DEBUG_UI
	// F6: FPS の計測の表示(部分ごとの時間。2026-11-19)。
	if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F6)) {
		FrameProfiler::ToggleOverlay();
	}
#endif

	// シーンマネージャの更新
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Update);
	SceneManager::Update(deltatime);
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Update);

	// SoundManagerの更新(鳴り終わったSE Voiceの後片付け)
	SoundManager::Update(deltatime);

}

#if GAME_ENABLE_DEBUG_UI
// 自走検証用: 環境変数 TPS_SCENE_SHOT=名前:フレーム数 を立てて起動すると、そのフレームで描き終えた画面を debug_output/名前.png へ保存する
// (タイトル・ステージセレクトなど、台本が動かない画面の見た目の確認用)。TPS_SCENE_PAD=1 なら、コントローラーを最後に使った扱いにする。
static void DebugSceneShot()
{
	static int frame = 0;
	static bool done = false;
	static std::string name;
	static int target = -1;
	if (done) { return; }
	if (target < 0) {
		char* value = nullptr;
		std::size_t length = 0;
		if (_dupenv_s(&value, &length, "TPS_SCENE_SHOT") == 0 && value != nullptr) {
			const std::string text(value);
			const std::size_t colon = text.find(':');
			name = text.substr(0, colon);
			target = (colon == std::string::npos) ? 60 : std::atoi(text.c_str() + colon + 1);
		}
		std::free(value);
		if (target < 0) { done = true; return; }
		char* pad = nullptr;
		if (_dupenv_s(&pad, &length, "TPS_SCENE_PAD") == 0 && pad != nullptr && std::string(pad) == "1") {
			GamepadInput::GetInstance().SetLastUsedPad(true);
		}
		std::free(pad);
	}
	if (++frame < target) { return; }
	done = true;
	std::filesystem::create_directories(DebugOutput::Dir());
	Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
	IDXGISwapChain* swapChain = Renderer::GetSwapChain();
	if (swapChain && SUCCEEDED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
		const std::wstring path = std::filesystem::path(DebugOutput::Dir() + "/" + name + ".png").wstring();
		DirectX::SaveWICTextureToFile(Renderer::GetDeviceContext(), backBuffer.Get(), GUID_ContainerFormatPng, path.c_str());
	}
}
#endif

void gamedraw(uint64_t deltatime) 
{
	// GPU の時間を測るフレームの始まり(Debug / Develop だけ)。
	FrameProfiler::BeginGpuFrame();

	// レンダリング前処理
	Renderer::Begin();

	// ImGuiの1フレームを開始する。
	// Scene内やGameUIでImGuiを使う前に呼び出す必要がある。
#if GAME_ENABLE_IMGUI
	ImGuiSystem::BeginFrame();
#endif

	// シーンマネージャの描画
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Draw);
	SceneManager::Draw(deltatime);

	// デバッグUIの描画
#if GAME_ENABLE_DEBUG_UI
	DebugUI::Render();
	FrameProfiler::DrawOverlay();
#endif
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Draw);

	// ImGuiの描画を確定してDirectX11へ送る。
#if GAME_ENABLE_IMGUI
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::ImGuiRender);
	FrameProfiler::BeginGpu(FrameProfiler::Gpu::ImGuiRender);
	ImGuiSystem::EndFrame();
	FrameProfiler::EndGpu(FrameProfiler::Gpu::ImGuiRender);
	FrameProfiler::EndCpu(FrameProfiler::Cpu::ImGuiRender);
#endif
#if GAME_ENABLE_DEBUG_UI
	DebugSceneShot();
#endif
	FrameProfiler::EndGpuFrame();

	// レンダリング後処理(画面に出す。モニターの更新に合わせて待つ)
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Present);
	Renderer::End();
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Present);
}

void gamedispose() 
{
	// シーンマネージャの終了処理
	SceneManager::Dispose();

	// ステージをまたいで取っておいたキャラのモデルとクリップを捨てる(描画の後片付けより前に)。
	PlayerAnimationComponent::ReleaseSharedResources();

	// SoundManagerの終了処理
	SoundManager::Dispose();

	// CameraManagerの終了処理
	CameraManager::Dispose();

	// ImGui本体の終了処理
#if GAME_ENABLE_IMGUI
	ImGuiSystem::Dispose();
#endif

	// 空の終了処理
	SkyRenderer::Dispose();

	// シャドウマップの終了処理
	ShadowMap::Dispose();

	// レンダラの終了処理
	Renderer::Dispose();

}

void gameloop()
{
	uint64_t delta_time = 0;

	// フレームの待ち時間を計算する
	static FPS fpsrate(65);

	// FPS の計測: 前のフレームを締めて記録する(Debug / Develop だけ)。
	FrameProfiler::BeginFrame();

	// 新しい画面の出し方(フリップモデル)の時は、次の画面の塗り替えに間に合う所まで待ってからフレームを始める
	// (入力を読む前に待つので、入力から画面に出るまでの遅れも短くなる。2026-11-20 案Y。system/FramePacing)。
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Wait);
	FramePacing::WaitForFrame();
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Wait);

	// 前回実行されてからの経過時間を計算する
	delta_time = fpsrate.BeginFrame();

	// 更新処理、描画処理を呼び出す
	gameupdate(delta_time);
	gamedraw(delta_time);

	// 規定時間までWAIT。新しい画面の出し方の時は上の待ち合わせでペースがそろうので使わない
	// (古い方式では 65FPS の待ちと 60Hz の画面待ちが食い違い、時々 1フレームが 2回分の長さになっていた)。
	FrameProfiler::BeginCpu(FrameProfiler::Cpu::Wait);
	if (!FramePacing::IsFlipActive()) {
		fpsrate.EndFrame();
	}
	FrameProfiler::EndCpu(FrameProfiler::Cpu::Wait);

}






