#pragma once

#include "CoreMinimal.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "AnimNode_FullBodySwing.generated.h"

USTRUCT()
struct FFullBodySwingBone
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Swing")
	FBoneReference Bone;

	/** A point on the moving material, in bone space (cm). Also works on leaf bones. */
	UPROPERTY(EditAnywhere, Category="Swing")
	FVector LocalTip = FVector(0, 0, -10);
};

USTRUCT()
struct FFullBodySwingCapsule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Contact")
	FBoneReference Start;

	UPROPERTY(EditAnywhere, Category="Contact")
	FBoneReference End;

	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", Units="cm"))
	float Radius = 5.f;
};

USTRUCT()
struct FFullBodyFloorInfluence
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Contact")
	FBoneReference Bone;

	UPROPERTY(EditAnywhere, Category="Contact")
	FVector LocalPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Contact", meta=(ClampMin="0", ClampMax="1"))
	float Weight = 1.f;
};

/** A skinned point on the edge of a garment or appendage. */
USTRUCT()
struct FFullBodyFloorSample
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Contact", meta=(TitleProperty="Bone"))
	TArray<FFullBodyFloorInfluence> Influences;
};

/** Simulate a set of independent pivots. Put successive levels of a chain in successive nodes. */
USTRUCT(BlueprintInternalUseOnly)
struct FULLBODYRIG_API FAnimNode_FullBodySwing : public FAnimNode_SkeletalControlBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Swing", meta=(TitleProperty="Bone"))
	TArray<FFullBodySwingBone> Bones;

	/** Optional common anchor for detecting discontinuities in the incoming animation. */
	UPROPERTY(EditAnywhere, Category="Swing")
	FBoneReference MotionRoot;

	UPROPERTY(EditAnywhere, Category="Swing", meta=(ClampMin="0.5", Units="Hz"))
	float Frequency = 4.f;

	UPROPERTY(EditAnywhere, Category="Swing", meta=(ClampMin="0.1", ClampMax="1"))
	float DampingRatio = 0.65f;

	UPROPERTY(EditAnywhere, Category="Swing", meta=(ClampMin="0", ClampMax="1"))
	float Inertia = 0.5f;

	UPROPERTY(EditAnywhere, Category="Swing", meta=(ClampMin="0", ClampMax="80", Units="deg"))
	float MaxAngle = 10.f;

	/** Fraction of gravity added to the already posed material. */
	UPROPERTY(EditAnywhere, Category="Swing", meta=(ClampMin="0"))
	float GravityScale = 0.2f;

	UPROPERTY(EditAnywhere, Category="Contact")
	TArray<FFullBodySwingCapsule> Colliders;

	/** Target contact height above the mesh origin. Negative disables the floor. */
	UPROPERTY(EditAnywhere, Category="Contact", meta=(Units="cm"))
	float FloorClearance = -1.f;

	/** If empty, use the spring tips for floor contact. */
	UPROPERTY(EditAnywhere, Category="Contact")
	TArray<FFullBodyFloorSample> FloorSamples;

	virtual bool NeedsDynamicReset() const override { return true; }
	virtual void ResetDynamics(ETeleportType InTeleportType) override;
	virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;
	virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
	virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;
	virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output,
		TArray<FBoneTransform>& OutBoneTransforms) override;

private:
	struct FParticle
	{
		FVector Target = FVector::ZeroVector;
		FVector Offset = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		bool bInitialized = false;
	};

	TArray<FParticle> Particles;
	FVector PreviousRoot = FVector::ZeroVector;
	float PendingTime = 0.f;

	void SolveContacts(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& Transforms) const;
};
