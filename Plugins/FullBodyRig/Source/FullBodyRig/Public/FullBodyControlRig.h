#pragma once

#include "CoreMinimal.h"
#include "ControlRig.h"
#include "ControlRigRuntimeAsset.h"
#include "FullBodyRigProfile.h"
#include "FullBodyControlRig.generated.h"

class UFullBodyPoseAsset;

/** RigVM requires a concrete type for its editor data even for a native rig without a graph.
 *  The class is visible to uncooked -game. The subobject is stripped by the cooker. */
UCLASS()
class FULLBODYRIG_API UFullBodyRigEditorData final : public UObject
{
	GENERATED_BODY()
public:
	virtual bool IsEditorOnly() const override { return true; }
};

/** Sequencer instantiates a fresh rig from this asset for each game world.
 *  A bare native UControlRig class has no asset reference in UE 5.9. */
UCLASS()
class FULLBODYRIG_API UFullBodyRigDefinition final : public UControlRigRuntimeAsset
{
	GENERATED_BODY()
public:
	virtual UClass* GetRigVMHostClass() const override;
	virtual bool InitializeInstance(URigVMHost* Instance) override;
};

/** Native Control Rig. Sequencer owns one instance per binding, including the serialized profile. */
UCLASS(Abstract, NotBlueprintable)
class FULLBODYRIG_API UFullBodyControlRig : public UControlRig
{
	GENERATED_BODY()

public:
	UFullBodyControlRig(const FObjectInitializer& Initializer);
	static UFullBodyControlRig* Create(UObject* Outer, USkeletalMeshComponent* Mesh, UFullBodyRigProfile* Data, bool bLayered);

	UPROPERTY(VisibleAnywhere, Category="Rig")
	TObjectPtr<UFullBodyRigProfile> Profile;

	/** Sequencer can rebuild its channels before the possessable has been resolved. */
	UPROPERTY() TObjectPtr<USkeletalMesh> ReferenceMesh;
	bool bSolveHelpers = true;
	/** Step height is sampled on the game thread. No world queries on the animation thread. */
	TSharedPtr<TAtomic<float>> StepHeight;

	virtual void Initialize(bool bInitRigUnits = true) override;
	virtual void SetBoneInitialTransformsFromSkeletalMeshComponent(USkeletalMeshComponent* Mesh, bool bUseAnimInstance = false) override;
	virtual bool Execute_Internal(const FName& Event) override;
	virtual const TArray<FName>& GetSupportedEvents() const override;
	virtual bool SupportsEvent(const FName& Event) const override;
	virtual FRigControlValue GetControlValueFromGlobalTransform(const FName& Name, const FTransform& Global,
		ERigTransformType::Type Type) override;
	virtual FTransform GetControlLocalTransform(const FName& Name) override;
#if WITH_EDITOR
	// Layered offsets live outside the transactional hierarchy in UControlRig.
	DECLARE_DELEGATE_TwoParams(FManualInput, FName, const FRigControlValue&);
	FManualInput OnManualInput;
	virtual void SetControlValueImpl(const FName& Name, const FRigControlValue& Value, bool bNotify = true,
		const FRigControlModifiedContext& Context = FRigControlModifiedContext(), bool bSetupUndo = true,
		bool bPython = false, bool bFixEulerFlips = false) override;
#endif
	bool Ready() const;
	FRigControlValue ChannelValue(FName Name) const;
	bool UsesIK(const FFullBodyLimb& Limb) const;
	void Match(const FFullBodyLimb& Limb, bool bIK);
	void SetGrip(bool bLeft, float Amount, FName Finger = NAME_None);
	void ResetPart(EFullBodyPart Part);
	void SetDesiredLocal(const FFullBodyJoint& Joint, const FTransform& Local);
	/** The supplied FK pose already includes the current platform displacement. */
	void RecordStepHeight(EFullBodyPart Part);
	void SetGoal(const FFullBodyLimb& Limb, const FTransform& Goal, const FVector& Pole);
	FullBodyRig::FLimbPose ReadLimb(const FFullBodyLimb& Limb) const;
	FTransform Bone(FName Id, bool bLocal = false) const;
	const TMap<EFullBodyPart, FullBodyRig::FReach>& GetReach() const { return Reach; }
	TArray<FName> Controls(EFullBodyPart Part) const;
	void SetGroup(EFullBodyPart Part);

private:
	void BuildHierarchy(USkeletalMesh* Asset);
	void BindStep(USkeletalMeshComponent* Mesh);
	void Inverse();
	void Forward();
	void CaptureGarment();
	void Drape();
	void UpdateShapes();
	TMap<FName, FTransform> Input;
	TMap<FName, FQuat> InputPanels;
	TMap<EFullBodyPart, FVector> InputLegs;
	TMap<EFullBodyPart, FullBodyRig::FReach> Reach;
	int32 VisibleModes = INDEX_NONE;
	TMap<EFullBodyPart, FVector> LastBend;
	EFullBodyPart VisiblePart = EFullBodyPart::All;
};

UCLASS(NotBlueprintable, meta=(DisplayName="斯菲因 · 全身摆姿"))
class FULLBODYRIG_API USpheneControlRig : public UFullBodyControlRig
{
	GENERATED_BODY()
};

UCLASS(NotBlueprintable, meta=(DisplayName="雅修特拉 · 全身摆姿"))
class FULLBODYRIG_API UYshtolaControlRig : public UFullBodyControlRig
{
	GENERATED_BODY()
};
