#pragma once
#include <string>
#include "CAnimationClip.h"

// =============================================================
//  CAnimationClipIO : 自作アニメーションの保存・読み込み
//
//  1行1項目のテキスト形式（手で直しても読めるように）。
//    CLIP name=BuildSwing fps=30 duration=0.45 loop=0 blend=Additive fadeIn=0.08 fadeOut=0.12
//    KEY bone=mixamorig:RightArm ch=RotX t=0.1 v=-40 in=0 out=0 interp=Hermite tangent=Auto
//  キーの無い関節・チャンネルは書かない（スパース）。
// =============================================================
namespace CAnimationClipIO
{
    bool Save(const CAnimationClip& clip, const std::string& fileName);
    bool Load(const std::string& fileName, CAnimationClip& outClip);
}
