#pragma once

#include "CoreMinimal.h"
#include "Components/SkinnedMeshComponent.h"
#include "FullBodyRigProfile.h"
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

	/** LOD 0 vertex data, contact masks, helper responses and CPU morphs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Full Body Rig")
	TObjectPtr<UFullBodyRigProfile> Profile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bHelpers = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bBaseCorrectives = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bLiveCorrectives = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bFullInspection = false;

	/** Ground response for loose fabric and shallow sole/skin compression, in mesh space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	bool bGarmentFloor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Full Body Rig")
	float FloorHeightCm = 0.f;

	/** Optional right-foot step. Its top face supplies the height in mesh space. */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="Full Body Rig")
	TObjectPtr<AActor> RightFootStep;

	TSharedPtr<TAtomic<float>> StepHeight = MakeShared<TAtomic<float>>(0.f);
	bool UpdateStep();

	UPROPERTY(Transient, VisibleAnywhere, BlueprintReadOnly, Category="Full Body Rig")
	FString BindingError;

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

	/** Reusable by the editor viewport and the surface sampler. Input is component space. */
	bool RefreshSurface(TConstArrayView<FTransform> Pose = {});
	bool IsBound() const { return Source != nullptr; }
	const TArray<FVector>& GetSurface() const { return Positions; }
	const TArray<uint32>& GetTriangles() const { return Indices; }
	const TArray<FVector>& GetRest() const { return Rest; }
	const TArray<FTransform>& GetEvaluatedPose() const { return EvaluatedPose; }
	int32 GetMorphSamples() const { return MorphSamples; }
	double GetSurfaceMs() const { return SurfaceMs; }

	virtual void BeginPlay() override;
	virtual void OnUnregister() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Source;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMesh> BoundAsset;

	UPROPERTY(Transient)
	TObjectPtr<UFullBodyRigProfile> MorphProfile;

	bool bWasHidden = false;
	int32 MorphSamples = 0;
	double SurfaceMs = 0;
	TArray<bool> PreviousMaterials;
	bool bEditorPreview = false;
	int32 PreviousLOD = 0;
	EVisibilityBasedAnimTickOption PreviousTickOption{};
	TArray<FVector> Rest;
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FColor> SurfaceColors;
	TArray<FColor> ContactMaterials;
	TArray<FIntPoint> Seams;
	TArray<uint32> Indices;
	TArray<FTransform> EvaluatedPose;
	TArray<FMatrix44f> Matrices;
	TArray<FProcMeshTangent> Tangents;
	struct FWeight
	{
		int32 Bone;
		float Amount;
	};
	TArray<FWeight> SkinWeights;
	TArray<int32> WeightStarts;

	// Indices into this component's LOD. No assumptions about DCC vertex order.
	struct FFoldMesh
	{
		EFullBodyPart Part = EFullBodyPart::All;
		TArray<int32> Vertices;
		TArray<float> Along;
		TArray<FIntVector> Triangles;
	};
	TArray<FFoldMesh> Folds;
	void BuildFolds();
	void SolveFolds();

	struct FDrapeMesh
	{
		bool bCape = false;
		struct FPoint
		{
			int32 Vertex;
			double Mobility;
		};
		struct FEdge
		{
			int32 A, B;
			double RestLength;
		};
		TArray<FPoint> Points;
		TArray<FEdge> Edges;
		TArray<FIntVector> Faces;
		TArray<FIntPoint> Corners;
	};
	FDrapeMesh Drape;
	void BuildDrape();
	void SettleDrape();

	bool Fail(const FString& Reason);
	bool UpdateSurface(bool bCreate, TConstArrayView<FTransform> Pose);
	bool ApplyFloor();
	void ApplyCorrectives(TMap<FName, float>& MorphWeights);
};
