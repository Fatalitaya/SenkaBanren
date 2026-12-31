#pragma once

#include "CoreMinimal.h"
#include "Components/SkinnedMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "FullBodyRigComponent.generated.h"

class USkeletalMesh;
class USkeletalMeshComponent;
class UShapeComponent;

/** A moving world-space capsule. Zero half-axis makes a sphere. Units are centimetres. */
USTRUCT(BlueprintType)
struct FULLBODYRIG_API FFullBodyContact
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Contact")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Contact")
	FVector HalfAxis = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Contact", meta=(ClampMin="0"))
	float Radius = 1.f;
};

/** Three bone or socket positions drive a Blender corrective. Straight is zero degrees. */
USTRUCT(BlueprintType)
struct FULLBODYRIG_API FJointCorrective
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint")
	FName Start;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint")
	FName Joint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint")
	FName End;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint")
	FName MorphTarget;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint", meta=(ClampMin="0", ClampMax="180"))
	float StartDegrees = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Joint", meta=(ClampMin="0", ClampMax="180"))
	float FullDegrees = 110.f;

	float Weight(const FVector& A, const FVector& B, const FVector& C) const;
};

/**
 * Attach under a skeletal mesh with Allow CPU Access enabled on LOD 0.
 * Animation stays on the source. This component draws the corrected surface during play.
 */
UCLASS(ClassGroup=(Animation), meta=(BlueprintSpawnableComponent))
class FULLBODYRIG_API UFullBodyRigComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UFullBodyRigComponent(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig", meta=(TitleProperty="MorphTarget"))
	TArray<FJointCorrective> JointCorrectives;

	/** Replace these probes from Blueprint as the contacting objects move. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	TArray<FFullBodyContact> Contacts;

	/** Track moving sphere and capsule components, including shapes attached to animated sockets. */
	UPROPERTY(BlueprintReadWrite, Transient, Category="Full Body Rig")
	TArray<TObjectPtr<UShapeComponent>> ContactShapes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bSelfContact = true;

	/** Linear RGB from bake_v028.py stores hardness, toughness and the local depth limit / 50 mm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Full Body Rig")
	bool bUseContactVertexColors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig", meta=(ClampMin="0", ClampMax="50"))
	float MaxIndentationMm = 12.f;

	UFUNCTION(BlueprintCallable, Category="Full Body Rig")
	bool BindSurface(USkeletalMeshComponent* Mesh);

	UFUNCTION(BlueprintCallable, Category="Full Body Rig")
	void UnbindSurface();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Source;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> BoundAsset;

	bool bWasHidden = false;
	int32 PreviousLOD = 0;
	EVisibilityBasedAnimTickOption PreviousTickOption{};
	TArray<FVector> Rest;
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FColor> SurfaceColors;
	TArray<uint32> Indices;

	bool UpdateSurface(bool bCreate);
};
