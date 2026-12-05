#include	<cassert>
#include	<iostream>
#include	"CAnimationData.h"
#include	"LoadProfiler.h"

const aiScene* CAnimationData::LoadAnimation(const std::string filename, const std::string name)
{
	LoadProfiler::Scope loadProfile(LoadProfiler::Cat::Clip);
	// シーン情報を構築
	m_Animation[name] = m_importer.ReadFile(
		filename.c_str(),
		aiProcess_ConvertToLeftHanded);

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
