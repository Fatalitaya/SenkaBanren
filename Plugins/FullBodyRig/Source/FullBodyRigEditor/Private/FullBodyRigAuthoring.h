#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "FullBodyRigProfile.h"
#include "FullBodyRigAuthoring.generated.h"

class UFullBodyRigProfile;
class USkeletalMesh;
class ULevelSequence;
class USkeletalMeshComponent;
class UMovieSceneControlRigParameterTrack;
class UMovieSceneControlRigParameterSection;
class UFullBodyControlRig;
class UFullBodyPoseAsset;

UCLASS()
class UFullBodyRigAuthoring : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Full Body Rig")
	static UFullBodyRigProfile* BakeProfile(USkeletalMesh* Mesh, FName Character);

	static UMovieSceneControlRigParameterTrack* AddTrack(ULevelSequence* Sequence, FGuid Binding,
		USkeletalMeshComponent* Mesh, UFullBodyRigProfile* Profile, bool bLayered);
	static bool Key(UMovieSceneControlRigParameterSection* Section, UFullBodyControlRig* Rig,
		EFullBodyPart Part, FFrameNumber Time, TOptional<FFrameNumber> Protect = {});
	static UFullBodyPoseAsset* SavePose(UFullBodyControlRig* Rig, EFullBodyPart Part, const FString& BaseName,
		const FString& Directory = TEXT("/Game/SenkaBanren/Demo/Rig/Poses"));

	/** Used by the opt-in lab authoring script, with a new sequence only. */
	UFUNCTION(BlueprintCallable, Category="Full Body Rig")
	static bool AddExample(ULevelSequence* Sequence, FGuid Binding, USkeletalMeshComponent* Mesh, bool bSavePoses = true);
};
