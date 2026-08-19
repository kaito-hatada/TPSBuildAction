#include	"Application.h"
#include	"system/renderer.h"
#include	"system/BuildConfig.h"

#if GAME_ENABLE_IMGUI
#include	"system/ImGuiSystem.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include	"system/DebugUI.h"
#endif

#include    "system/CDirectInput.h"
#include	"system/Scene/scenemanager.h"
#include	"system/CameraManager.h"
#include	"fpscontrol.h"


void gameinit() 
{
	// レンダラの初期化    
	Renderer::Init();

	// DirectInputの初期化
	CDirectInput::GetInstance().Init(Application::GetHInstance(), 
		Application::GetWindow(),
		Application::GetWidth(),
		Application::GetHeight());

	// ImGui本体の初期化
	// DebugUIだけでなく、ポーズ画面やメニュー画面でも使用する。
#if GAME_ENABLE_IMGUI
	ImGuiSystem::Init(Renderer::GetDevice(), Renderer::GetDeviceContext());
#endif

	// CameraManagerの初期化
	CameraManager::Init();

	// シーンマネージャの初期化
	SceneManager::Init();

	// 本編用Sceneから開始する。
	SceneManager::SetCurrentScene("GameScene");

}

void gameupdate(uint64_t deltatime)
{
	CDirectInput::GetInstance().GetKeyBuffer();		// キーボードの状態を取得
	CDirectInput::GetInstance().GetMouseState();	// マウスの状態を取得

	// シーンマネージャの更新
	SceneManager::Update(deltatime);

}

void gamedraw(uint64_t deltatime) 
{
	// レンダリング前処理
	Renderer::Begin();

	// ImGuiの1フレームを開始する。
	// Scene内やGameUIでImGuiを使う前に呼び出す必要がある。
#if GAME_ENABLE_IMGUI
	ImGuiSystem::BeginFrame();
#endif

	// シーンマネージャの描画
	SceneManager::Draw(deltatime);

	// デバッグUIの描画
#if GAME_ENABLE_DEBUG_UI
	DebugUI::Render();
#endif

	// ImGuiの描画を確定してDirectX11へ送る。
#if GAME_ENABLE_IMGUI
	ImGuiSystem::EndFrame();
#endif

	// レンダリング後処理
	Renderer::End();
}

void gamedispose() 
{
	// シーンマネージャの終了処理
	SceneManager::Dispose();

	// CameraManagerの終了処理
	CameraManager::Dispose();

	// ImGui本体の終了処理
#if GAME_ENABLE_IMGUI
	ImGuiSystem::Dispose();
#endif

	// レンダラの終了処理
	Renderer::Dispose();

}

void gameloop()
{
	uint64_t delta_time = 0;

	// フレームの待ち時間を計算する
	static FPS fpsrate(65);

	// 前回実行されてからの経過時間を計算する
	delta_time = fpsrate.BeginFrame();

	// 更新処理、描画処理を呼び出す
	gameupdate(delta_time);
	gamedraw(delta_time);

	// 規定時間までWAIT
	fpsrate.EndFrame();

}






