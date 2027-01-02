#include "AnimGraphNode_FullBodySwing.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, FullBodyRigGraph)

FText UAnimGraphNode_FullBodySwing::GetControllerDescription() const
{
	return NSLOCTEXT("FullBodyRig", "Swing", "Full Body Rig Swing");
}

FText UAnimGraphNode_FullBodySwing::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (Node.Bones.IsEmpty() || TitleType == ENodeTitleType::MenuTitle)
	{
		return GetControllerDescription();
	}
	return FText::Format(NSLOCTEXT("FullBodyRig", "SwingGroup", "{0}\n{1} ({2})"),
		GetControllerDescription(), FText::FromName(Node.Bones[0].Bone.BoneName), Node.Bones.Num());
}
