#include "renderer.h"
#include "camera.h"
#include "Camera/CameraFov.h"
#include "../application.h"

void Camera::Init()
{
}

void Camera::Dispose()
{

}


void Camera::Update(uint64_t deltatime)
{
	// 標準Cameraは自動更新を持たない。派生Cameraが必要に応じてdelta timeを使用する。
	(void)deltatime;
}

void Camera::Draw()
{
	// �r���[�ϊ����쐬
	m_viewmtx = 
		DirectX::XMMatrixLookAtLH(
			m_position, 
			m_lookat, 
			m_up);				// ����n�ɂ����@20230511 by suzuki.tomoki

	// DIRECTXTK�̃��\�b�h�͉E��n�@20230511 by suzuki.tomoki
	// �E��n�ɂ���ƂR�p�`���_�������v���ɂȂ�̂ŕ`�悳��Ȃ��Ȃ�̂Œ���
	// ���̃R�[�h�͊m�F�e�X�g�̂��߂Ɏc��
	//	m_ViewMatrix = m_ViewMatrix.CreateLookAt(m_Position, m_Target, up);					

	Renderer::SetViewMatrix(&m_viewmtx);

	//�v���W�F�N�V�����s��̐���
	// Vertical FOV. 50 deg matches the Fortnite reference framing (see docs/camera spec).
	const float kVerticalFovDegrees = CameraFov::GetDegrees();
	const float fieldOfView = DirectX::XMConvertToRadians(kVerticalFovDegrees);    // ����p
	
	float aspectRatio = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight());	// �A�X�y�N�g��	
	float nearPlane = 1.0f;       // �j�A�N���b�v
	float farPlane = 10000.0f;      // �t�@�[�N���b�v

	//�v���W�F�N�V�����s��̐���
	m_projmtx =
		DirectX::XMMatrixPerspectiveFovLH(
			fieldOfView, 
			aspectRatio, 
			nearPlane, 
			farPlane);	// ����n�ɂ����@20230511 by suzuki.tomoki

	// DIRECTXTK�̃��\�b�h�͉E��n�@20230511 by suzuki.tomoki
	// �E��n�ɂ���ƂR�p�`���_�������v���ɂȂ�̂ŕ`�悳��Ȃ��Ȃ�̂Œ���
	// ���̃R�[�h�͊m�F�e�X�g�̂��߂Ɏc��
//	projectionMatrix = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fieldOfView, aspectRatio, nearPlane, farPlane);

	Renderer::SetProjectionMatrix(&m_projmtx);
}
