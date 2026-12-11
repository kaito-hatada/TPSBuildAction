#pragma once
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include	<dinput.h>

#pragma comment(lib,"dinput8.lib")
#pragma comment(lib,"dxguid.lib")	

class CDirectInput{
private:
	LPDIRECTINPUT8			m_dinput{};				// DirectInput8�I�u�W�F�N�g
	LPDIRECTINPUTDEVICE8	m_dikeyboard{};			// �L�[�{�[�h�f�o�C�X
	LPDIRECTINPUTDEVICE8	m_dimouse{};			// �}�E�X�f�o�C�X
	char					m_keybuffer[256]{};		// �L�[�{�[�h�o�b�t�@
	char					m_oldkeybuffer[256]{};	// �O��̓��̓L�[�{�[�h�o�b�t�@
	DIMOUSESTATE2			m_MouseState{};			// �}�E�X�̏��
	DIMOUSESTATE2			m_MouseStateTrigger{};	// �}�E�X�̏��
	POINT					m_MousePoint{};			// �}�E�X���W
	int						m_width{};				// �}�E�X�̂w���W�ő�
	int						m_height{};				// �}�E�X�̂x���W�ő�
	HWND					m_hwnd{};
	bool					m_isCursorHidden{};		// カーソルを非表示にしているか
	bool					m_isCursorConfined{};	// カーソルをウィンドウ内に固定(ClipCursor)しているか
	char					m_remoteKeybuffer[256]{};	// 遠隔検証(TPS_ENABLE_REMOTE)で注入されるキーの状態
	LONG					m_remoteMouseMoveX{};		// 遠隔検証で注入される視点移動量X
	LONG					m_remoteMouseMoveY{};		// 遠隔検証で注入される視点移動量Y
	BYTE					m_remoteMouseButtons[8]{};	// 遠隔検証で注入されるマウスボタン
	CDirectInput() :m_dinput(nullptr), m_dikeyboard(nullptr), m_dimouse(nullptr) {
	}
public:

	// -----------------------------
	//  遠隔検証(TPS_ENABLE_REMOTE)からの入力注入。
	//  この時は本物の入力を読まないので、そのまま上書きしてよい。
	// -----------------------------
	void SetRemoteKey(int keyno, bool down) {
		if (keyno >= 0 && keyno < 256) {
			m_remoteKeybuffer[keyno] = down ? static_cast<char>(0x80) : 0;
		}
	}
	void SetRemoteMouseButton(int buttonIndex, bool down) {
		if (buttonIndex >= 0 && buttonIndex < 8) {
			m_remoteMouseButtons[buttonIndex] = down ? static_cast<BYTE>(0x80) : 0;
		}
	}
	void AddRemoteMouseMove(int deltaX, int deltaY) {
		m_remoteMouseMoveX += deltaX;
		m_remoteMouseMoveY += deltaY;
	}
	void ClearRemoteInput() {
		memset(m_remoteKeybuffer, 0, sizeof(m_remoteKeybuffer));
		memset(m_remoteMouseButtons, 0, sizeof(m_remoteMouseButtons));
		m_remoteMouseMoveX = 0;
		m_remoteMouseMoveY = 0;
	}

	CDirectInput(const CDirectInput&) = delete;
	CDirectInput& operator=(const CDirectInput&) = delete;
	CDirectInput(CDirectInput&&) = delete;
	CDirectInput& operator=(CDirectInput&&) = delete;

	static CDirectInput& GetInstance(){
		static CDirectInput Instance;
		return Instance;
	}

	// AI の自走検証で起動された時(TPS_ENABLE_DEBUG_SCRIPT / TPS_ENABLE_EDITOR_SCRIPT=1)か。
	// その時は依頼者の作業を邪魔しないよう、マウスを奪わない(前面に出さない・カーソルを隠さない/閉じ込めない/
	// 中央へ戻さない)。スクリプトは本物の入力を使わないので、本物のマウス・キーボード入力も読まない。
	static bool IsAutomationLaunch(){
		static const bool automation = [](){
			const char* names[] = { "TPS_ENABLE_DEBUG_SCRIPT", "TPS_ENABLE_EDITOR_SCRIPT", "TPS_ENABLE_REMOTE" };
			for (const char* name : names) {
				char value[8]{};
				const DWORD length = GetEnvironmentVariableA(name, value, sizeof(value));
				if (length == 1 && value[0] == '1') {
					return true;
				}
			}
			return false;
		}();
		return automation;
	}

	~CDirectInput(){
		Dispose();
	}

	//----------------------------------
	// DirectInput ��������
	//
	//		P1 : �C���X�^���X�l
	//		P2 : �E�C���h�E�n���h���l
	//
	//	�߂�l
	//		true : ����������
	//		false : ���������s
	//----------------------------------
	bool Init(HINSTANCE hInst,HWND hwnd,int width,int height){
		HRESULT	hr;
		hr = DirectInput8Create(hInst, DIRECTINPUT_VERSION, IID_IDirectInput8, (void **)&m_dinput, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// �L�[�{�[�h�f�o�C�X����
		m_dinput->CreateDevice(GUID_SysKeyboard, &m_dikeyboard, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// �f�[�^�t�H�[�}�b�g�̐ݒ�
		hr = m_dikeyboard->SetDataFormat(&c_dfDIKeyboard);
		if(FAILED(hr)) {
			return false;
		}
		
		// �������x���̐ݒ�
		hr = m_dikeyboard->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
		if(FAILED(hr)) {
			return false;
		}

		// �}�E�X�f�o�C�X����
		m_dinput->CreateDevice(GUID_SysMouse, &m_dimouse, NULL);
		if(FAILED(hr)) {
			return false;
		}

		// �f�[�^�t�H�[�}�b�g�̐ݒ�
		hr = m_dimouse->SetDataFormat(&c_dfDIMouse2);
		if(FAILED(hr)) {
			return false;
		}
		
		// �������x���̐ݒ�
		hr = m_dimouse->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
		if(FAILED(hr)) {
			return false;
		}

		// �f�o�C�X�̐ݒ�
		DIPROPDWORD diprop;
		diprop.diph.dwSize = sizeof(diprop);
		diprop.diph.dwHeaderSize = sizeof(diprop.diph);
		diprop.diph.dwObj = 0;
		diprop.diph.dwHow = DIPH_DEVICE;
		diprop.dwData = DIPROPAXISMODE_REL;							// ���Βl���[�h
		m_dimouse->SetProperty(DIPROP_AXISMODE, &diprop.diph);		// �����[�h�̐ݒ�


		DIPROPRANGE diprg;
		diprg.diph.dwSize = sizeof(diprg);
		diprg.diph.dwHeaderSize = sizeof(diprg.diph);
		diprg.diph.dwObj = DIJOFS_X;
		diprg.diph.dwHow = DIPH_BYOFFSET;
		diprg.lMin = 0;
		diprg.lMax = width - 1;

		m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);		// �w�����͈̔͂�w��
		diprg.diph.dwObj = DIJOFS_Y;
		diprg.diph.dwHow = DIPH_BYOFFSET;
		diprg.lMin = 0;
		diprg.lMax = height - 1;
		m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);	// �x�����͈̔͂�w��

		m_hwnd = hwnd;

		m_height = height;
		m_width  = width;

		return true;
	}

	//----------------------------------
	// �}�E�X��Ԏ擾����
	//----------------------------------
	void GetMouseState(){
		HRESULT	hr;

		DIMOUSESTATE2		mouseStateOld = m_MouseState;

		GetCursorPos(&m_MousePoint);
		ScreenToClient(m_hwnd, &m_MousePoint);
		if (IsAutomationLaunch()) {
			// 自走検証中は本物のマウス入力を読まない。
			m_MouseState = {};
			m_MouseStateTrigger = {};
			// 遠隔検証(TPS_ENABLE_REMOTE)から注入された視点移動・ボタンを反映する。
			m_MouseState.lX = m_remoteMouseMoveX;
			m_MouseState.lY = m_remoteMouseMoveY;
			m_remoteMouseMoveX = 0;
			m_remoteMouseMoveY = 0;
			for (int cnt = 0; cnt < 8; cnt++) {
				const BYTE now = m_remoteMouseButtons[cnt];
				m_MouseStateTrigger.rgbButtons[cnt] = ((mouseStateOld.rgbButtons[cnt] ^ now) & now);
				m_MouseState.rgbButtons[cnt] = now;
			}
			return;
		}

		// �f�o�C�X�̔F��
		hr = m_dimouse->Acquire();

		hr = m_dimouse->GetDeviceState(sizeof(m_MouseState),&m_MouseState);
		if (SUCCEEDED(hr)){
			for (int cnt = 0; cnt < 8; cnt++)
			{
				m_MouseStateTrigger.rgbButtons[cnt] = ((mouseStateOld.rgbButtons[cnt] ^ m_MouseState.rgbButtons[cnt]) & m_MouseState.rgbButtons[cnt]);
			}
		}
		else{
			// �t�H�[�J�X�������Ɠǂ߂��A�Ō�̏��(�������܂܁E�������u��)���c���Ė��t���[���u�����Ƃ��Ă���(Alt �������ĕʂ̃E�B���h�E���N���b�N)�B�ǂ߂Ȃ����͑S�����������Ƃɂ���(2026-12-11)�B
			m_MouseState = {};
			m_MouseStateTrigger = {};
			if(hr == DIERR_INPUTLOST){
				// �f�o�C�X�̔F��
				hr = m_dimouse->Acquire();
			}
		}	
	}

	//----------------------------------
	// �}�E�X�w���W�擾����
	//----------------------------------
	int GetMousePosX() const{
		return m_MousePoint.x;
	}

	//----------------------------------
	// �}�E�X�x���W�擾����
	//----------------------------------
	int GetMousePosY() const{
		return m_MousePoint.y;
	}

	//----------------------------------
	// �}�E�X���{�^���`�F�b�N
	//----------------------------------

	//----------------------------------
	// マウスX方向の移動量を取得する
	//----------------------------------
	int GetMouseMoveX() const {
		// DirectInputの相対移動量を返す。DebugFreeCameraの視点回転で使用する。
		return static_cast<int>(m_MouseState.lX);
	}

	//----------------------------------
	// マウスY方向の移動量を取得する
	//----------------------------------
	int GetMouseMoveY() const {
		// DirectInputの相対移動量を返す。DebugFreeCameraの視点回転で使用する。
		return static_cast<int>(m_MouseState.lY);
	}
	// Mouse wheel movement this frame (relative). Positive = wheel up. Always 0 during automation launch.
	int GetMouseWheelDelta() const {
		return static_cast<int>(m_MouseState.lZ);
	}
	bool GetMouseLButtonCheck() const{
		if(m_MouseState.rgbButtons[0] & 0x80){
			return true;
		}else{
			return false;	
		}
	}

	//----------------------------------
	// �}�E�X�E�{�^���`�F�b�N
	//----------------------------------
	bool GetMouseRButtonCheck() const{
		if(m_MouseState.rgbButtons[1] & 0x80){
			return true;
		}else{
			return false;	
		}
	}

	//----------------------------------
	// �}�E�X�����{�^���`�F�b�N
	//----------------------------------
	bool GetMouseCButtonCheck() const{
		if(m_MouseState.rgbButtons[2] & 0x80){
			return true;
		}else{
			return false;	
		}
	}

	bool GetMouseButtonCheck(int buttonIndex) const {
		if (buttonIndex < 0 || buttonIndex >= 8) {
			return false;
		}
		return (m_MouseState.rgbButtons[buttonIndex] & 0x80) != 0;
	}

	//----------------------------------
	// �}�E�X���{�^���`�F�b�N(�g���K�[)
	//----------------------------------
	bool GetMouseLButtonTrigger() const {
		if (m_MouseStateTrigger.rgbButtons[0] & 0x80) {
			return true;
		}
		else {
			return false;
		}
	}

	//----------------------------------
	// �}�E�X�E�{�^���`�F�b�N(�g���K�[)
	//----------------------------------
	bool GetMouseRButtonTrigger() const {
		if (m_MouseStateTrigger.rgbButtons[1] & 0x80) {
			return true;
		}
		else {
			return false;
		}
	}

	//----------------------------------
	// �}�E�X�����{�^���`�F�b�N(�g���K�[)
	//----------------------------------
	bool GetMouseCButtonTrigger() const {
		if (m_MouseStateTrigger.rgbButtons[2] & 0x80) {
			return true;
		}
		else {
			return false;
		}
	}

	bool GetMouseButtonTrigger(int buttonIndex) const {
		if (buttonIndex < 0 || buttonIndex >= 8) {
			return false;
		}
		return (m_MouseStateTrigger.rgbButtons[buttonIndex] & 0x80) != 0;
	}

	//----------------------------------
	// �L�[�{�[�h�o�b�t�@�擾����
	//----------------------------------
	void GetKeyBuffer(){
		HRESULT	hr;
		if (IsAutomationLaunch()) {
			// 自走検証中は本物のキーボード入力を読まない。
			memcpy(&m_oldkeybuffer, m_keybuffer, sizeof(m_keybuffer));
			memset(m_keybuffer, 0, sizeof(m_keybuffer));
			// 遠隔検証(TPS_ENABLE_REMOTE)から注入されたキーの状態を反映する。
			memcpy(m_keybuffer, m_remoteKeybuffer, sizeof(m_keybuffer));
			return;
		}
		// �f�o�C�X�̔F��
		hr = m_dikeyboard->Acquire();
		// �O��̏�Ԃ�ۑ�
		memcpy(&m_oldkeybuffer,m_keybuffer,sizeof(m_keybuffer));
		hr = m_dikeyboard->GetDeviceState(sizeof(m_keybuffer),(LPVOID)&m_keybuffer);
			// Alt+Tab�E���̃E�B���h�E�̃N���b�N�Ńt�H�[�J�X�������Ɠǂݎ��Ȃ��Ȃ�A�Ō�̉�����Ԃ��c��(Alt �������ꂽ�܂܂ɂȂ��ĉE�X�e�B�b�N�̎��_���~�܂�)�B�ǂ߂Ȃ����͑S�������������ɂ���B
			if(FAILED(hr)){
				memset(m_keybuffer, 0, sizeof(m_keybuffer));
			}
		if(hr == DIERR_INPUTLOST){
			// �f�o�C�X�̔F��
			hr = m_dikeyboard->Acquire();
		}
	}

	//----------------------------------
	// �L�[��������Ă��邩�ǂ�����`�F�b�N����
	//		p1 :�@�`�F�b�N�������L�[�ԍ�
	//	�߂�l
	//		true : �w�肳�ꂽ�L�[��������Ă���
	//----------------------------------
	bool CheckKeyBuffer(int keyno){
		if(m_keybuffer[keyno] & 0x80){
			return true;
		}
		else{
			return false;
		}
	}

	//----------------------------------
	// �L�[��������Ă��邩�ǂ�����`�F�b�N����
	//		p1 :�@�`�F�b�N�������L�[�ԍ�(�g���K�[)
	//	�߂�l
	//		true : �w�肳�ꂽ�L�[��������Ă���
	//----------------------------------
	bool CheckKeyBufferTrigger(int keyno){
		if(((m_keybuffer[keyno]^m_oldkeybuffer[keyno]) & m_keybuffer[keyno]) & 0x80){
			return true;
		}
		else{
			return false;
		}
	}

	//----------------------------------
	// DirectInput �I������
	//----------------------------------
	void Dispose(){
		ReleaseCursorCaptureForFocusLoss();
		if(m_dikeyboard!=nullptr){
			m_dikeyboard->Release();
		}
		if(m_dimouse!=nullptr){
			m_dimouse->Release();
		}
		if(m_dinput!=nullptr){
			m_dinput->Release();
		}
	}	

	//----------------------------------
	// �J�[�\���ʒu���ʒ����ɂ���
	//----------------------------------
	void SetCursorPosition() {
		if (IsAutomationLaunch()) {
			return;   // 自走検証中は前面に出さず、カーソルも動かさない
		}

		int x = GetSystemMetrics(SM_CXSCREEN);
		int y = GetSystemMetrics(SM_CYSCREEN);
		SetForegroundWindow(m_hwnd);
		SetActiveWindow(m_hwnd);
		SetFocus(m_hwnd);
		SetCursorPos(x/2, y/2);
	}

	//----------------------------------
	// マウスカーソルの表示/非表示とウィンドウ内への拘束(ClipCursor)を、
	// それぞれ独立に切り替える。hideは非表示化(通常プレイ中の視点操作用)、
	// confineはウィンドウ内へのClipCursor拘束(壁編集中もマウスがゲーム外へ
	// 出ないようにするため、非表示state非表示とは無関係に維持できる)。
	// ShowCursorはアプリ単位ではなくシステム全体に影響する参照カウント方式のため、
	// 状態が変化した時だけ呼び、毎フレーム無条件には呼ばない。
	//----------------------------------
	void UpdateCursorCapture(bool hide, bool confine) {
		if (IsAutomationLaunch()) {
			// 自走検証中はカーソルを隠さない・閉じ込めない。
			hide = false;
			confine = false;
		}
		if (hide != m_isCursorHidden) {
			m_isCursorHidden = hide;
			ShowCursor(hide ? FALSE : TRUE);
		}

		if (!confine) {
			if (m_isCursorConfined) {
				m_isCursorConfined = false;
				ClipCursor(nullptr);
			}
			return;
		}

		m_isCursorConfined = true;

		// ウィンドウの移動・最大化/元に戻すでクライアント領域が変わっても
		// 追従できるよう、拘束中は毎フレーム範囲を再計算する。
		RECT clientRect{};
		GetClientRect(m_hwnd, &clientRect);
		POINT topLeft{ clientRect.left, clientRect.top };
		POINT bottomRight{ clientRect.right, clientRect.bottom };
		ClientToScreen(m_hwnd, &topLeft);
		ClientToScreen(m_hwnd, &bottomRight);
		RECT clipRect{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };
		ClipCursor(&clipRect);
	}

	//----------------------------------
	// ウィンドウがフォーカスを失った時に呼ぶ。ShowCursor(FALSE)はシステム全体の
	// カーソル表示に影響するため、フォーカスが外れたまま非表示/拘束状態を残さない
	// よう、ここで強制的に解放する。
	//----------------------------------
	void ReleaseCursorCaptureForFocusLoss() {
		if (m_isCursorHidden) {
			m_isCursorHidden = false;
			ShowCursor(TRUE);
		}
		if (m_isCursorConfined) {
			m_isCursorConfined = false;
			ClipCursor(nullptr);
		}
	}
};



