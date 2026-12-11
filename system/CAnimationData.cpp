#include	<cassert>
#include	<iostream>
#include	"CAnimationData.h"
#include	"LoadProfiler.h"
#include	<string>
#include	<unordered_set>

namespace {
// Assimp 6 は Mixamo の FBX の前回転を持つ骨で、動きのチャンネルを「骨名_$AssimpFbx$_Rotation」の補助ノードへ付ける
// (5.2.5 は骨そのもので、値は「前回転 × 回転」)。ゲームは骨の名前でチャンネルを探すので、5.2.5 と同じ形に直す(5.2.5 では何も変わらない)。
// 位置のキーは RetargetAnimationToModel でモデルの初期位置に置き換わる。
void RenameFbxRotationChannels(const aiScene* scene)
{
	static const std::string kSuffix = "_$AssimpFbx$_Rotation";
	if (!scene) {
		return;
	}
	for (unsigned int a = 0; a < scene->mNumAnimations; ++a) {
		aiAnimation* animation = scene->mAnimations[a];
		if (!animation) {
			continue;
		}
		std::unordered_set<std::string> names;
		for (unsigned int c = 0; c < animation->mNumChannels; ++c) {
			names.insert(animation->mChannels[c]->mNodeName.C_Str());
		}
		for (unsigned int c = 0; c < animation->mNumChannels; ++c) {
			aiNodeAnim* channel = animation->mChannels[c];
			const std::string name = channel->mNodeName.C_Str();
			if (name.size() <= kSuffix.size() || name.compare(name.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0) {
				continue;
			}
			const std::string bone = name.substr(0, name.size() - kSuffix.size());
			if (names.count(bone) != 0) {
				continue;
			}
			// 5.2.5 と同じく「前回転 × 回転」にし、位置は骨の長さの補助ノードの値にする
			if (const aiNode* pre = scene->mRootNode ? scene->mRootNode->FindNode((bone + "_$AssimpFbx$_PreRotation").c_str()) : nullptr) {
				aiVector3D scaling, position;
				aiQuaternion preRotation;
				pre->mTransformation.Decompose(scaling, preRotation, position);
				for (unsigned int k = 0; k < channel->mNumRotationKeys; ++k) {
					channel->mRotationKeys[k].mValue = preRotation * channel->mRotationKeys[k].mValue;
				}
			}
			if (const aiNode* translation = scene->mRootNode ? scene->mRootNode->FindNode((bone + "_$AssimpFbx$_Translation").c_str()) : nullptr) {
				const aiVector3D offset(translation->mTransformation.a4, translation->mTransformation.b4, translation->mTransformation.c4);
				for (unsigned int k = 0; k < channel->mNumPositionKeys; ++k) {
					channel->mPositionKeys[k].mValue = offset;
				}
			}
			channel->mNodeName.Set(bone);
			names.insert(bone);
		}
	}
}
}
const aiScene* CAnimationData::LoadAnimation(const std::string filename, const std::string name)
{
	LoadProfiler::Scope loadProfile(LoadProfiler::Cat::Clip);
	// シーン情報を構築
	m_Animation[name] = m_importer.ReadFile(
		filename.c_str(),
		aiProcess_ConvertToLeftHanded);
	RenameFbxRotationChannels(m_Animation[name]);

	if (m_Animation[name] == nullptr) {
		std::cout << " animation load error " << filename  << " " << m_importer.GetErrorString();
	}

	return m_Animation[name];
}

// 指定した名前のアニメーションデータを取得する
aiAnimation* CAnimationData::GetAnimation(const char* name, int idx) {

	auto it = m_Animation.find(name);
	if (it == m_Animation.end() || it->second == nullptr) {
		return nullptr;
	}

	if (idx < 0 || static_cast<unsigned int>(idx) >= it->second->mNumAnimations) {
		return nullptr;
	}

	aiAnimation* animation = it->second->mAnimations[idx];

	return animation;
}
