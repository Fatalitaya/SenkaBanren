#pragma once

#include "AnimGraphNode_SkeletalControlBase.h"
#include "AnimNode_FullBodySwing.h"
#include "AnimGraphNode_FullBodySwing.generated.h"

UCLASS()
class UAnimGraphNode_FullBodySwing : public UAnimGraphNode_SkeletalControlBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Settings")
	FAnimNode_FullBodySwing Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetControllerDescription() const override;
	virtual const FAnimNode_SkeletalControlBase* GetNode() const override { return &Node; }
};
