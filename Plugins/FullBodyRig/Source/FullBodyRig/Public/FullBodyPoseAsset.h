#pragma once

#include "CoreMinimal.h"
#include "FullBodyRigProfile.h"
#include "FullBodyPoseAsset.generated.h"

class UFullBodyControlRig;

USTRUCT()
struct FFullBodyPoseGoal
{
	GENERATED_BODY()

	/** Directions in the rest frame of the limb's parent. Positions in units of limb length. */
	UPROPERTY() FVector Offset = FVector::ZeroVector;
	UPROPERTY() FVector Pole = FVector::ZeroVector;
	UPROPERTY() FQuat Rotation = FQuat::Identity;
	UPROPERTY() bool bIK = false;
};

UCLASS(BlueprintType)
class FULLBODYRIG_API UFullBodyPoseAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Pose") FName SourceCharacter;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Pose") EFullBodyPart Region = EFullBodyPart::All;
	UPROPERTY(VisibleAnywhere, Category="Pose") TMap<FName,FQuat> Rotations;
	UPROPERTY(VisibleAnywhere, Category="Pose") FVector PelvisOffset = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, Category="Pose") TMap<EFullBodyPart,FFullBodyPoseGoal> Goals;

	bool Capture(const UFullBodyControlRig* Rig, EFullBodyPart Part);
	bool Apply(UFullBodyControlRig* Rig, EFullBodyPart Mask, bool bMirror, float Alpha) const;
};
