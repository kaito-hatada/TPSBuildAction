#include	<algorithm>
#include	<iostream>
#include	"CAnimationMesh.h"
#include	"utility.h"

bool CAnimationMesh::s_InterpolateKeys = true;

void CAnimationMesh::SetCurentAnimation(aiAnimation * currentanimation) {
	m_CurrentAnimation = currentanimation;
}

// ノードツリー表示(debug用)
static void DispNodeTree(CTreeNode<std::string>* ptree) 
{
	std::cout << ptree->m_nodedata << std::endl;

	for (unsigned int n = 0; n < ptree->m_children.size(); n++)
	{
		DispNodeTree(ptree->m_children[n].get());
	}
}
static int WrapFrameIndex(int frame, unsigned int keyCount)
{
	if (keyCount == 0) {
		return 0;
	}

	const int count = static_cast<int>(keyCount);
	const int wrapped = frame % count;
	return wrapped < 0 ? wrapped + count : wrapped;
}

static int SampleFrameIndex(int frame, unsigned int keyCount, bool loop)
{
	if (keyCount == 0) {
		return 0;
	}

	if (loop) {
		return WrapFrameIndex(frame, keyCount);
	}

	const int lastFrame = static_cast<int>(keyCount) - 1;
	return std::clamp(frame, 0, lastFrame);
}

static bool IsSamePosition(const aiVector3D& a, const aiVector3D& b)
{
	const aiVector3D diff = a - b;
	return diff.SquareLength() <= 0.0001f;
}

static bool IsSameRotation(const aiQuaternion& a, const aiQuaternion& b)
{
	const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
	return std::fabs(std::fabs(dot) - 1.0f) <= 0.0001f;
}

static unsigned int GetLoopAwarePositionKeyCount(const aiNodeAnim* nodeAnim)
{
	const unsigned int keyCount = nodeAnim ? nodeAnim->mNumPositionKeys : 0;
	if (keyCount <= 2) {
		return keyCount;
	}

	const aiVector3D& first = nodeAnim->mPositionKeys[0].mValue;
	const aiVector3D& last = nodeAnim->mPositionKeys[keyCount - 1].mValue;
	return IsSamePosition(first, last) ? keyCount - 1 : keyCount;
}

static unsigned int GetLoopAwareRotationKeyCount(const aiNodeAnim* nodeAnim)
{
	const unsigned int keyCount = nodeAnim ? nodeAnim->mNumRotationKeys : 0;
	if (keyCount <= 2) {
		return keyCount;
	}

	const aiQuaternion& first = nodeAnim->mRotationKeys[0].mValue;
	const aiQuaternion& last = nodeAnim->mRotationKeys[keyCount - 1].mValue;
	return IsSameRotation(first, last) ? keyCount - 1 : keyCount;
}
bool CAnimationMesh::CalculateSkinnedBounds(Vector3& outMin, Vector3& outMax) const
{
	if (m_vertices.empty()) {
		return false;
	}

	const float limit = std::numeric_limits<float>::max();
	outMin = Vector3(limit, limit, limit);
	outMax = Vector3(-limit, -limit, -limit);

	for (const auto& vertex : m_vertices) {
		Matrix4x4 combined(
			0.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 0.0f, 0.0f);
		bool hasWeight = false;

		for (int i = 0; i < 4; ++i) {
			if (vertex.BoneIndex[i] < 0 || vertex.BoneWeight[i] <= 0.0f) {
				continue;
			}

			for (const auto& bonePair : m_BoneDictionary) {
				if (bonePair.second.idx != vertex.BoneIndex[i]) {
					continue;
				}

				combined += bonePair.second.Matrix * vertex.BoneWeight[i];
				hasWeight = true;
				break;
			}
		}

		if (!hasWeight) {
			combined = Matrix4x4::Identity;
		}

		const Vector3 transformed = Vector3::Transform(vertex.Position, combined);
		outMin.x = transformed.x < outMin.x ? transformed.x : outMin.x;
		outMin.y = transformed.y < outMin.y ? transformed.y : outMin.y;
		outMin.z = transformed.z < outMin.z ? transformed.z : outMin.z;
		outMax.x = transformed.x > outMax.x ? transformed.x : outMax.x;
		outMax.y = transformed.y > outMax.y ? transformed.y : outMax.y;
		outMax.z = transformed.z > outMax.z ? transformed.z : outMax.z;
	}

	return true;
}

void CAnimationMesh::Draw()
{
	// メッシュ描画
	m_StaticMeshRenderer.Draw();
}


void CAnimationMesh::Load(std::string filename, std::string texturedirectory) 
{
	// メッシュ読み込み
	CStaticMesh::Load(filename, texturedirectory);

	// アニメーションデータ(ASSIMP用）
	std::unordered_map<std::string, GM31::GE::myAssimp::BONE> assimp_BoneDictionary{};	// 20240714 DX化

	// ボーン辞書取得（ボーン名をキーにしてボーン情報が取れる）
	assimp_BoneDictionary = GM31::GE::myAssimp::GetBoneDictionary();					// 20240714 DX化

	for (auto& asimpbone : assimp_BoneDictionary) {										// 20240714 DX化
		BONE dxbone;																	// 20240714 DX化	

		dxbone.meshname = asimpbone.second.meshname;									// 20240714 DX化
		dxbone.armaturename = asimpbone.second.armaturename;							// 20240714 DX化
		dxbone.bonename = asimpbone.second.bonename;									// 20240714 DX化
		dxbone.idx = asimpbone.second.idx;												// 20240714 DX化

		dxbone.OffsetMatrix = utility::aiMtxToDxMtx(asimpbone.second.OffsetMatrix);
		dxbone.AnimationMatrix = Matrix4x4::Identity;										// 20240714 DX化
		dxbone.Matrix = Matrix4x4::Identity;												// 20240714 DX化

		dxbone.weights.clear();															// 20240714 DX化
		for (auto& asimpweight : asimpbone.second.weights)								// 20240714 DX化	
		{
			WEIGHT dxweight;															// 20240714 DX化			
			dxweight.bonename = asimpweight.bonename;									// 20240714 DX化
			dxweight.meshname = asimpweight.meshname;									// 20240714 DX化
			dxweight.vertexindex = asimpweight.vertexindex;								// 20240714 DX化
			dxweight.weight = asimpweight.weight;										// 20240714 DX化
			dxbone.weights.push_back(dxweight);											// 20240714 DX化		
		}																				// 20240714 DX化

		m_BoneDictionary[asimpbone.first] = dxbone;										// 20240714 DX化
	}																	

	// ボーン名ツリー取得
	m_AssimpNodeNameTree = GM31::GE::myAssimp::GetBoneNameTree();

	// レンダラ初期化
	m_StaticMeshRenderer.Init(*this);

}

// 階層構造を考慮したボーンコンビネーション行列を更新
void CAnimationMesh::UpdateBoneMatrix(
	CTreeNode<std::string>* ptree, 
	Matrix4x4 matrix)														// 20240714 DX化	
{
	// ノード名からボーン辞書を使ってボーン情報を取得
	BONE* bone = &m_BoneDictionary[ptree->m_nodedata];						// 20240714 DX化		

	Matrix4x4 bonecombination;												// 20240714 DX化；

	// ボーンオフセット行列×ボーンアニメメーション行列×逆ボーンオフセット行列
	bonecombination = bone->OffsetMatrix * bone->AnimationMatrix * matrix;	// 20240714 DX化
	bone->Matrix = bonecombination;											// 20240714 DX化

	// 自分の姿勢を表す行列を作成
	Matrix4x4 mybonemtx;													// 20240714 DX化
	mybonemtx = bone->AnimationMatrix * matrix;								// 20240714 DX化
	// 子ノードに対して再帰的に処理											// 20240714 DX化
	for (unsigned int n = 0; n < ptree->m_children.size(); n++)				// 20240714 DX化
	{																		// 20240714 DX化
		UpdateBoneMatrix(ptree->m_children[n].get(), mybonemtx);			// 20240714 DX化
	}																		// 20240714 DX化
}

// ローカルポーズ生成
void CAnimationMesh::BuildLocalPoseMap(
	const aiAnimation* animationdata,
	float CurrentFrame,
	std::unordered_map<std::string, SRTQ>& localposemap,
	bool loop)
{
	const aiAnimation* animation = animationdata;
	if (!animation) {
		return;
	}

	for (unsigned int c = 0; c < animation->mNumChannels; c++)
	{
		aiNodeAnim* nodeAnim = animation->mChannels[c];
		if (!nodeAnim || nodeAnim->mNumRotationKeys == 0 || nodeAnim->mNumPositionKeys == 0) {
			continue;
		}

		int f;

		const unsigned int rotationKeyCount = loop
			? GetLoopAwareRotationKeyCount(nodeAnim)
			: nodeAnim->mNumRotationKeys;
		const unsigned int positionKeyCount = loop
			? GetLoopAwarePositionKeyCount(nodeAnim)
			: nodeAnim->mNumPositionKeys;

		// Keys are one per frame. Blend the key at floor(frame) with the next one by the fraction,
		// so the pose changes every game frame (60FPS) even though clips have 30 keys/sec (2026-11-21).
		const float baseFrame = std::floor(CurrentFrame);
		const int frame0 = static_cast<int>(baseFrame);
		const float blend = s_InterpolateKeys ? std::clamp(CurrentFrame - baseFrame, 0.0f, 1.0f) : 0.0f;
		f = SampleFrameIndex(frame0, rotationKeyCount, loop);
		aiQuaternion rot = nodeAnim->mRotationKeys[f].mValue;
		if (blend > 0.0f) {
			const int f1 = SampleFrameIndex(frame0 + 1, rotationKeyCount, loop);
			aiQuaternion blended;
			aiQuaternion::Interpolate(blended, rot, nodeAnim->mRotationKeys[f1].mValue, blend);
			rot = blended.Normalize();
		}

		f = SampleFrameIndex(frame0, positionKeyCount, loop);
		aiVector3D pos = nodeAnim->mPositionKeys[f].mValue;
		if (blend > 0.0f) {
			const int f1 = SampleFrameIndex(frame0 + 1, positionKeyCount, loop);
			pos = pos + (nodeAnim->mPositionKeys[f1].mValue - pos) * blend;
		}

		Vector3 s = { 1.0f,1.0f,1.0f };
		Vector3 t = { pos.x,pos.y,pos.z };
		Quaternion r{};

		r.x = rot.x;
		r.y = rot.y;
		r.z = rot.z;
		r.w = rot.w;

		SRTQ srtq;
		srtq.scale = s;
		srtq.pos = t;
		srtq.rot = Vector3(0, 0, 0);
		srtq.quat = r;

		localposemap[nodeAnim->mNodeName.C_Str()] = srtq;
	}
}

void CAnimationMesh::Update(BoneCombMatrix& bonecombarray, float CurrentFrame)
{
	Update(bonecombarray, CurrentFrame, true);
}

void CAnimationMesh::Update(BoneCombMatrix& bonecombarray, float CurrentFrame, bool loop)
{
	// アニメーションデータ取得
	aiAnimation* animation = m_CurrentAnimation;
	if (!animation) {
		return;
	}

	// ローカルポーズを生成
	std::unordered_map<std::string, SRTQ> localpose;
	BuildLocalPoseMap(
		m_CurrentAnimation,
		CurrentFrame,
		localpose,
		loop);

	// Let the owner edit the local pose (custom keyframe clips)
	if (m_LocalPoseModifier) {
		m_LocalPoseModifier(localpose);
	}

	// localpose の中身を 1 件ずつ取り出す
	for (auto& pair : localpose) {
		// map の「キー（ボーン名）」と「値（SRTQデータ）」を明示的に取り出す
		const std::string& bonename = pair.first;   // ボーンの名前
		SRTQ& srtq = pair.second;                   // 位置・回転・スケールの情報

		// ノード名からボーン辞書を使ってassimpのボーン情報を取得
		BONE* bone = &m_BoneDictionary[bonename];

		Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
		Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
		Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

		// ローカル座標からボーンのアニメーション行列を作成
		bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
	}


	UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);		// 20240714 DX化	

	// ボーンコンビネーション行列の配列をセット
	for (const auto& bone : m_BoneDictionary)
	{
		bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();	// 20240714 DX化
	}
}
