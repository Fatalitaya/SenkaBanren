#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "FullBodyRigProfile.generated.h"

class USkeletalMesh;

UENUM(BlueprintType)
enum class EFullBodyPart : uint8
{
	All, Body, Head, LeftArm, RightArm, LeftHand, RightHand, LeftLeg, RightLeg
};

USTRUCT(BlueprintType)
struct FULLBODYRIG_API FFullBodyJoint
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Rig") FName Id;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName Bone;
	UPROPERTY(VisibleAnywhere, Category="Rig") EFullBodyPart Part = EFullBodyPart::Body;
	UPROPERTY(VisibleAnywhere, Category="Rig") int32 Index = INDEX_NONE;
	UPROPERTY(VisibleAnywhere, Category="Rig") int32 Parent = INDEX_NONE;
	UPROPERTY(VisibleAnywhere, Category="Rig") FTransform RestLocal;
	UPROPERTY(VisibleAnywhere, Category="Rig") FTransform RestGlobal;
	/** Rotation vector in the local bone frame, in radians. */
	UPROPERTY(EditAnywhere, Category="Rig") FVector Closed = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct FULLBODYRIG_API FFullBodyLimb
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Rig") EFullBodyPart Part = EFullBodyPart::LeftArm;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName Upper;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName Lower;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName End;
	UPROPERTY(EditAnywhere, Category="Rig") FVector PoleDirection = FVector::RightVector;
	UPROPERTY(EditAnywhere, Category="Rig", meta=(ClampMin="1", ClampMax="179")) float MaxFlexion = 160.f;
	/** Maximum compression of one side of a closed elbow or knee, in mm. */
	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="70")) float FoldLimitMm = 0.f;
	/** Lateral redistribution at the edge of a pressure patch. */
	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="0.5")) float FoldSpread = .2f;
	UPROPERTY(VisibleAnywhere, Category="Rig") float Length = 0;
	FName Goal() const;
	FName Pole() const;
	FName Switch() const;
	bool IsArm() const { return Part == EFullBodyPart::LeftArm || Part == EFullBodyPart::RightArm; }
};

USTRUCT()
struct FULLBODYRIG_API FFullBodyHelper
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Rig") FName Bone;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName Parent;
	UPROPERTY(VisibleAnywhere, Category="Rig") FName Child;
	UPROPERTY(VisibleAnywhere, Category="Rig") FTransform Rest;
	UPROPERTY(EditAnywhere, Category="Rig", meta=(ClampMin="0", ClampMax="1")) float Follow = 0.5f;
};

USTRUCT()
struct FULLBODYRIG_API FFullBodyMorph
{
	GENERATED_BODY()

	UPROPERTY() TArray<int32> Indices;
	UPROPERTY() TArray<FVector3f> Deltas;
};

UENUM()
enum class EFullBodyZone : uint8
{
	Other, Trunk, Head, Cape, Hair, Skirt, Tail,
	UpperArmL, ForearmL, PalmL, FingersL, ThighL, CalfL, BootL, SleeveL,
	UpperArmR, ForearmR, PalmR, FingersR, ThighR, CalfR, BootR, SleeveR,
	ThumbL, ThumbR,
	Count UMETA(Hidden)
};

USTRUCT()
struct FULLBODYRIG_API FFullBodyMaterial
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="1")) float Hardness = 0.2f;
	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="1")) float Spread = 0.5f;
	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="50")) float DepthMm = 4.f;

	FColor Encode() const;
};

UENUM()
enum class EFullBodyPanel : uint8 { Front, Side, Back };

USTRUCT()
struct FULLBODYRIG_API FFullBodySkirtLink
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, Category="Garment") FName Bone;
	UPROPERTY(VisibleAnywhere, Category="Garment") EFullBodyPart Leg = EFullBodyPart::LeftLeg;
	UPROPERTY(VisibleAnywhere, Category="Garment") EFullBodyPanel Panel = EFullBodyPanel::Front;
	UPROPERTY(VisibleAnywhere, Category="Garment") int32 Segment = 0;
	UPROPERTY() FTransform RestGlobal;
};

/** Sparse, rest-space corrective calibrated against one mesh's LOD 0. */
USTRUCT()
struct FULLBODYRIG_API FFullBodyCorrective
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Corrective") FName Joint;
	UPROPERTY(EditAnywhere, Category="Corrective") float StartDegrees = 15.f;
	UPROPERTY(EditAnywhere, Category="Corrective") float FullDegrees = 100.f;
	UPROPERTY(EditAnywhere, Category="Corrective", meta=(ClampMin="0", ClampMax="2")) float Strength = 1.f;
	UPROPERTY() FVector Axis = FVector::ZeroVector;
	UPROPERTY() TArray<int32> Indices;
	UPROPERTY() TArray<FVector3f> Radial;
	UPROPERTY() TArray<FVector3f> Slide;
};

/** Profile data is baked from a specific render mesh. Never assume Blender and UE indices coincide. */
UCLASS(BlueprintType)
class FULLBODYRIG_API UFullBodyRigProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rig") TSoftObjectPtr<USkeletalMesh> Mesh;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rig") FName Character;
	UPROPERTY() TObjectPtr<class UFullBodyRigDefinition> Definition;
	UPROPERTY(VisibleAnywhere, Category="Rig", meta=(TitleProperty="Bone")) TArray<FFullBodyJoint> Joints;
	UPROPERTY(EditAnywhere, Category="Rig", meta=(TitleProperty="End")) TArray<FFullBodyLimb> Limbs;
	UPROPERTY(EditAnywhere, Category="Rig", meta=(TitleProperty="Bone")) TArray<FFullBodyHelper> Helpers;
	UPROPERTY(EditAnywhere, Category="Corrective", meta=(TitleProperty="Joint")) TArray<FFullBodyCorrective> Correctives;
	UPROPERTY(EditAnywhere, Category="Contact") TMap<EFullBodyZone, FFullBodyMaterial> Materials;
	UPROPERTY(EditAnywhere, Category="Corrective") float ElbowFullDegrees = 115;
	UPROPERTY(EditAnywhere, Category="Corrective") float KneeFullDegrees = 115;
	UPROPERTY(EditAnywhere, Category="Corrective") float ScapulaTravelCm = 1.2f;
	UPROPERTY(VisibleAnywhere, Category="Garment", meta=(TitleProperty="Bone")) TArray<FFullBodySkirtLink> Skirt;
	UPROPERTY(EditAnywhere, Category="Garment", meta=(ClampMin="0",ClampMax="1.25")) float SkirtFollow = 1.f;
	/** Quasi-static stretch and gravity response of a long panel after skinning. */
	UPROPERTY(EditAnywhere, Category="Garment", meta=(ClampMin="0",ClampMax="1")) float DrapeStrength = 0.f;

	UPROPERTY() TArray<EFullBodyZone> Zones;
	UPROPERTY() TMap<FName, FFullBodyMorph> Morphs;
	UPROPERTY() TArray<FColor> VertexColors;
	UPROPERTY() uint32 LayoutCRC = 0;

	static FString AssetPath(FName Character);
	static UFullBodyRigProfile* FindForMesh(const USkeletalMesh* Asset);
	const FFullBodyJoint* Joint(FName Id) const;
	const FFullBodyLimb* Limb(EFullBodyPart Part) const;
	bool Validate(const USkeletalMesh* Asset, FString& Error) const;
#if WITH_EDITOR
	bool Calibrate(USkeletalMesh* Asset, FName Id, FString& Error);
#endif
};

namespace FullBodyRig
{
	FULLBODYRIG_API bool Left(EFullBodyPart Part);
	FULLBODYRIG_API bool Hand(EFullBodyPart Part);
	FULLBODYRIG_API EFullBodyPart MirrorPart(EFullBodyPart Part);
	FULLBODYRIG_API FName MirrorName(FName Name);
	FULLBODYRIG_API FName FK(FName Bone);
	FULLBODYRIG_API FName Grip(bool bLeft, FName Finger = NAME_None);
	FULLBODYRIG_API const TArray<FName>& Fingers();

	struct FULLBODYRIG_API FLimbPose
	{
		FTransform Upper, Lower, End;
		FVector Bend(const FVector& Fallback) const;
		double Length() const;
	};

	struct FULLBODYRIG_API FReach
	{
		double ErrorMm = 0;
		bool bPoleSingular = false;
		FVector Bend = FVector::ZeroVector;
	};

	/** Rigid two-bone solve in component space. Preserves twist and target orientation. */
	FULLBODYRIG_API FReach Solve(FLimbPose& Pose, const FTransform& Target, const FVector& Pole,
		const FVector& PreviousBend, double MaxFlexion);
	FULLBODYRIG_API FTransform HelperTransform(const FFullBodyHelper& Helper, const FFullBodyJoint& A,
		const FFullBodyJoint& B, const FTransform& Parent, const FTransform& Child, double ScapulaTravel);
}
