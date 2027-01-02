#include "FullBodyControlRig.h"

#include "AnimationDataSource.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRigObjectBinding.h"
#include "Engine/SkeletalMesh.h"
#include "FullBodyRigComponent.h"
#include "IControlRigObjectBinding.h"
#include "Rigs/RigHierarchyController.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

namespace FullBodyRig
{
	static FRigElementKey BoneKey(FName Name) { return FRigElementKey(Name, ERigElementType::Bone); }
	static FRigElementKey ControlKey(FName Name) { return FRigElementKey(Name, ERigElementType::Control); }

	static FName StepReference(EFullBodyPart Part)
	{
		switch (Part)
		{
		case EFullBodyPart::Body: return TEXT("step_ref_pelvis");
		case EFullBodyPart::LeftLeg: return TEXT("step_ref_l");
		case EFullBodyPart::RightLeg: return TEXT("step_ref_r");
		default: return NAME_None;
		}
	}

	static double BalanceAt(double Height) { return FMath::SmoothStep(0., 34., Height); }

	static FString SideLabel(EFullBodyPart Part)
	{
		if (Part < EFullBodyPart::LeftArm) return TEXT("");
		return Left(Part) ? TEXT("左 · ") : TEXT("右 · ");
	}

	static FLinearColor ControlColor(EFullBodyPart Part)
	{
		if (Part < EFullBodyPart::LeftArm) return FLinearColor(1.f, .68f, .13f);
		return Left(Part) ? FLinearColor(.03f, .62f, 1.f) : FLinearColor(1.f, .17f, .09f);
	}

	static FName JointLabel(const FFullBodyJoint& J)
	{
		static const TMap<FName, FString> Labels{
			{TEXT("pelvis"), TEXT("骨盆")}, {TEXT("spine_01"), TEXT("腰椎 1")}, {TEXT("spine_02"), TEXT("腰椎 2")},
			{TEXT("spine_03"), TEXT("脊柱")}, {TEXT("spine_04"), TEXT("胸椎")}, {TEXT("spine_05"), TEXT("胸廓")},
			{TEXT("neck_01"), TEXT("颈根")}, {TEXT("neck_02"), TEXT("颈部")}, {TEXT("head"), TEXT("头部")},
			{TEXT("clavicle"), TEXT("锁骨")}, {TEXT("upperarm"), TEXT("上臂")}, {TEXT("lowerarm"), TEXT("前臂")},
			{TEXT("hand"), TEXT("手腕")}, {TEXT("thigh"), TEXT("大腿")}, {TEXT("calf"), TEXT("小腿")},
			{TEXT("foot"), TEXT("脚踝")}, {TEXT("ball"), TEXT("脚趾")}, {TEXT("thumb"), TEXT("拇指")},
			{TEXT("index"), TEXT("食指")}, {TEXT("middle"), TEXT("中指")}, {TEXT("ring"), TEXT("无名指")},
			{TEXT("pinky"), TEXT("小指")}
		};
		FString Id = J.Id.ToString();
		if (J.Part >= EFullBodyPart::LeftArm) Id.LeftChopInline(2);
		FString Suffix;
		if (Hand(J.Part)) { Suffix = TEXT(" ") + Id.Right(1); Id.LeftChopInline(3); }
		const FString* Label = Labels.Find(FName(*Id));
		return FName(*(SideLabel(J.Part) + (Label ? *Label : Id) + Suffix));
	}
}

using namespace FullBodyRig;

UClass* UFullBodyRigDefinition::GetRigVMHostClass() const
{
	const auto* Data = GetTypedOuter<UFullBodyRigProfile>();
	return Data && Data->Character == TEXT("Sphene") ? USpheneControlRig::StaticClass() : UYshtolaControlRig::StaticClass();
}

bool UFullBodyRigDefinition::InitializeInstance(URigVMHost* Instance)
{
	auto* Rig = Cast<UFullBodyControlRig>(Instance);
	if (!Rig || !Super::InitializeInstance(Instance)) return false;
	Rig->Profile = GetTypedOuter<UFullBodyRigProfile>();
	return Rig->Profile != nullptr;
}

UFullBodyControlRig::UFullBodyControlRig(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bCopyHierarchyBeforeConstruction = false;
	bResetInitialTransformsBeforeConstruction = false;
#if WITH_EDITOR
	ShapeLibraries.Emplace(FSoftObjectPath(TEXT("/ControlRig/Controls/DefaultGizmoLibrary.DefaultGizmoLibrary")));
#endif
}

UFullBodyControlRig* UFullBodyControlRig::Create(UObject* Outer, USkeletalMeshComponent* Mesh, UFullBodyRigProfile* Data, bool bLayered)
{
	FString Error;
	if (!Mesh || !Data || !Data->Validate(Mesh->GetSkeletalMeshAsset(), Error)) return nullptr;
	if (!Data->Definition) return nullptr;
	auto* Rig = Cast<UFullBodyControlRig>(Data->Definition->InstantiateObject(Outer, NAME_None, RF_Transactional));
	if (!Rig || Rig->Profile != Data) return nullptr;
	Rig->SetIsAdditive(bLayered);
	Rig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
	Rig->GetObjectBinding()->BindToObject(Mesh);
	Rig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, Mesh);
	Rig->Initialize();
	if (!Rig->Ready()) return nullptr;
	Rig->Evaluate_AnyThread();
	return Rig;
}

const TArray<FName>& UFullBodyControlRig::GetSupportedEvents() const
{
	static const TArray<FName> Events{ FRigUnit_BeginExecution::EventName, FRigUnit_InverseExecution::EventName };
	return Events;
}

bool UFullBodyControlRig::SupportsEvent(const FName& Event) const
{
	return GetSupportedEvents().Contains(Event);
}

void UFullBodyControlRig::Initialize(bool bInitRigUnits)
{
	PostInitInstanceIfRequired();
	Super::Initialize(bInitRigUnits);
	if (HasAnyFlags(RF_ClassDefaultObject)) return;
	const TSharedPtr<IControlRigObjectBinding> Binding = GetObjectBinding();
	USkeletalMeshComponent* Component = Binding ? Cast<USkeletalMeshComponent>(Binding->GetBoundObject()) : nullptr;
	USkeletalMesh* Asset = Component ? Component->GetSkeletalMeshAsset() : nullptr;
	if (Asset && !Profile && IsInGameThread()) Profile = UFullBodyRigProfile::FindForMesh(Asset);
	if (Profile && !Asset) Asset = ReferenceMesh ? ReferenceMesh.Get() : Profile->Mesh.Get();
	if (!Asset || !Profile || Profile->Mesh.Get() != Asset) return;
	ReferenceMesh = Asset;
	BindStep(Component);
	BuildHierarchy(Asset);
}

void UFullBodyControlRig::BindStep(USkeletalMeshComponent* Mesh)
{
	if (!IsInGameThread() || !Mesh || !Mesh->GetOwner()) return;
	StepHeight.Reset();
	TInlineComponentArray<UFullBodyRigComponent*> Components(Mesh->GetOwner());
	for (UFullBodyRigComponent* C : Components)
	{
		if (C->GetAttachParent() != Mesh || !C->RightFootStep) continue;
		C->UpdateStep();
		StepHeight = C->StepHeight;
		break;
	}
}

void UFullBodyControlRig::SetBoneInitialTransformsFromSkeletalMeshComponent(USkeletalMeshComponent* Mesh, bool bUseAnimInstance)
{
	Super::SetBoneInitialTransformsFromSkeletalMeshComponent(Mesh, bUseAnimInstance);
	BindStep(Mesh);
}

void UFullBodyControlRig::BuildHierarchy(USkeletalMesh* Asset)
{
	URigHierarchy* H = GetHierarchy();
	URigHierarchyController* Controller = H->GetController(true);
	if (!Controller) return;
	Input.Reset();
	InputPanels.Reset();
	InputLegs.Reset();
	VisibleModes = INDEX_NONE;
	Reach.Reset();
	LastBend.Reset();
	H->Reset();
	TGuardValue<bool> Suspend(H->GetSuspendNotificationsFlag(), true);
	Controller->ImportBones(Asset->GetRefSkeleton(), NAME_None, false, false, false, false);
	using Channel = ERigControlTransformChannel;
	using Part = EFullBodyPart;
	auto Add = [&](FName Name, FName Label, Part Group, FRigElementKey Parent, const FTransform& Offset,
		const FTransform& Value, FName Shape, double Scale, bool bMove, bool bOverride)
	{
		FRigControlSettings Settings;
		Settings.ControlType = ERigControlType::EulerTransform;
		Settings.DisplayName = Label;
		Settings.ShapeName = Shape;
		Settings.ShapeColor = ControlColor(Group);
		Settings.FilteredChannels = {Channel::ScaleX, Channel::ScaleY, Channel::ScaleZ};
		if (!bMove) Settings.FilteredChannels.Append({Channel::TranslationX, Channel::TranslationY, Channel::TranslationZ});
		if (bOverride) Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Override;
		Controller->AddControl(Name, Parent, Settings, FRigControlValue::Make(FEulerTransform(Value)), Offset,
			FTransform(FQuat::Identity, FVector::ZeroVector, FVector(Scale)), false);
	};
	for (const FFullBodyJoint& J : Profile->Joints)
	{
		const FRigElementKey Parent = H->GetFirstParent(BoneKey(J.Bone));
		const bool Pelvis = J.Id == TEXT("pelvis");
		// DefaultGizmoLibrary has a 100 cm diameter. Keep the handles local to each joint.
		const double Size = Pelvis ? .4 : Hand(J.Part) ? .033 : J.Part == Part::Body ? .29 :
			J.Part == Part::Head ? (J.Id == TEXT("head") ? .25 : .112) :
			J.Id.ToString().StartsWith(TEXT("ball_")) ? .105 : .166;
		Add(FK(J.Id), JointLabel(J), J.Part, Parent, J.RestLocal, FTransform::Identity,
			J.Part == Part::Body ? TEXT("Circle_Thick") : TEXT("Sphere_Thick"), Size, Pelvis, false);
	}
	for (const FFullBodyLimb& L : Profile->Limbs)
	{
		const FTransform Goal = Profile->Joint(L.End)->RestGlobal;
		const FVector Pole = Profile->Joint(L.Lower)->RestGlobal.GetLocation() + L.PoleDirection * (.55 * L.Length);
		const FString Prefix = SideLabel(L.Part);
		const FString Name = L.IsArm() ? TEXT("手") : TEXT("脚");
		Add(L.Goal(), FName(*(Prefix + Name + TEXT(" IK"))), L.Part, {}, FTransform::Identity, Goal,
			TEXT("Box_Thick"), L.IsArm() ? .112 : .152, true, true);
		Add(L.Pole(), FName(*(Prefix + (L.IsArm() ? TEXT("肘向") : TEXT("膝向")))), L.Part, {}, FTransform::Identity,
			FTransform(Pole), TEXT("Diamond_Thick"), .08, true, true);
		FRigControlSettings Settings;
		Settings.ControlType = ERigControlType::Bool;
		Settings.bShapeVisible = false;
		Settings.DisplayName = FName(*(Prefix + Name + TEXT(" · 启用 IK")));
		Controller->AddControl(L.Switch(), {}, Settings, FRigControlValue::Make(false), {}, {}, false);
		LastBend.Add(L.Part, L.PoleDirection);
	}
	// Keep the platform reference on the same channels as the matched controls.
	// A transient flag would be lost on undo, reverse playback or reopening a sequence.
	for (Part Group : {Part::Body, Part::LeftLeg, Part::RightLeg})
	{
		FRigControlSettings Settings;
		Settings.ControlType = ERigControlType::Float;
		Settings.bShapeVisible = false;
		Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Override;
		Settings.DisplayName = Group == Part::Body ? TEXT("骨盆 · 台阶基准") :
			FName(*(SideLabel(Group) + TEXT("脚 · 台阶基准")));
		Settings.MaximumValue = FRigControlValue::Make(60.f);
		Controller->AddControl(StepReference(Group), {}, Settings, FRigControlValue::Make(0.f), {}, {}, false);
	}
	for (bool bLeft : {true, false})
	{
		FRigControlSettings Settings;
		Settings.ControlType = ERigControlType::Float;
		Settings.bShapeVisible = false;
		Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Override;
		Settings.MinimumValue = FRigControlValue::Make(-1.f);
		Settings.MaximumValue = FRigControlValue::Make(1.f);
		const TCHAR* Labels[] = {TEXT("握紧"), TEXT("拇指弯曲"), TEXT("食指弯曲"), TEXT("中指弯曲"), TEXT("无名指弯曲"), TEXT("小指弯曲")};
		for (int32 I = 0; I <= Fingers().Num(); ++I)
		{
			Settings.DisplayName = FName(*(FString(bLeft ? TEXT("左手 · ") : TEXT("右手 · ")) + Labels[I]));
			Controller->AddControl(Grip(bLeft, I ? Fingers()[I-1] : NAME_None), {}, Settings,
				FRigControlValue::Make(-1.f), {}, {}, false);
		}
	}
	H->ResetPoseToInitial();
	UpdateShapes();
}

bool UFullBodyControlRig::Ready() const
{
	return Profile && GetHierarchy() && GetHierarchy()->Contains(ControlKey(FK(TEXT("pelvis"))));
}

FTransform UFullBodyControlRig::Bone(FName Id, bool bLocal) const
{
	const FFullBodyJoint* J = Profile ? Profile->Joint(Id) : nullptr;
	const FRigElementKey Key = BoneKey(J ? J->Bone : Id);
	return bLocal ? GetHierarchy()->GetLocalTransform(Key) : GetHierarchy()->GetGlobalTransform(Key);
}

FLimbPose UFullBodyControlRig::ReadLimb(const FFullBodyLimb& L) const
{
	return {Bone(L.Upper), Bone(L.Lower), Bone(L.End)};
}

FRigControlValue UFullBodyControlRig::GetControlValueFromGlobalTransform(const FName& Name, const FTransform& Global,
	ERigTransformType::Type Type)
{
	// UE's layered gizmo path subtracts the backwards pose even for Override
	// transforms. IK goals and poles are unparented pins with identity offsets.
	if (IsAdditive())
	{
		const FRigControlElement* Control = FindControl(Name);
		if (Control && !Control->CanTreatAsAdditive() &&
			GetHierarchy()->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform)
			return FRigControlValue::Make(FEulerTransform(Global));
	}
	return Super::GetControlValueFromGlobalTransform(Name, Global, Type);
}

FTransform UFullBodyControlRig::GetControlLocalTransform(const FName& Name)
{
	const FRigControlElement* Control = FindControl(Name);
	if (Control && !Control->CanTreatAsAdditive() &&
		GetHierarchy()->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform)
		return GetHierarchy()->GetLocalTransform(ControlKey(Name));
	return Super::GetControlLocalTransform(Name);
}

#if WITH_EDITOR
void UFullBodyControlRig::SetControlValueImpl(const FName& Name, const FRigControlValue& Value,
	bool bNotify, const FRigControlModifiedContext& Context, bool bSetupUndo, bool bPython, bool bFixEulerFlips)
{
	if (bNotify && bSetupUndo && IsInGameThread() && IsAdditive())
		OnManualInput.ExecuteIfBound(Name, Value);
	Super::SetControlValueImpl(Name, Value, bNotify, Context, bSetupUndo, bPython, bFixEulerFlips);
}
#endif

FRigControlValue UFullBodyControlRig::ChannelValue(FName Name) const
{
	FRigControlElement* Control = FindControl(Name);
	if (!Control) return {};
	if (IsAdditive() && Control->CanTreatAsAdditive())
		return GetControlValue(Control, ERigControlValueType::Current);
	// Absolute IK pins bypass the additive branch in UControlRig. The preferred Euler
	// angles can still hold the bind rotation while the hierarchy has the matched pose.
	return GetHierarchy()->GetControlValue(Control, ERigControlValueType::Current, false);
}

bool UFullBodyControlRig::UsesIK(const FFullBodyLimb& L) const
{
	return Ready() && GetHierarchy()->GetControlValue(ControlKey(L.Switch())).Get<bool>();
}

void UFullBodyControlRig::Inverse()
{
	URigHierarchy* H = GetHierarchy();
	CaptureGarment();
	for (const auto& Helper : Profile->Helpers) Input.Add(Helper.Bone, Bone(Helper.Bone,true));
	for (const FFullBodyJoint& J : Profile->Joints)
	{
		const FTransform Local = H->GetLocalTransform(BoneKey(J.Bone));
		Input.Add(J.Id, Local);
		const FTransform Value = Local.GetRelativeTransform(J.RestLocal);
		H->SetControlValue(ControlKey(FK(J.Id)), FRigControlValue::Make(FEulerTransform(Value)));
	}
	// In layered mode IK controls are absolute pins and the grip settings are overrides.
	// They must survive the backwards pass even when the source clip keeps moving.
	if (!IsAdditive())
	{
		for (const auto Part : {EFullBodyPart::Body, EFullBodyPart::LeftLeg, EFullBodyPart::RightLeg})
			H->SetControlValue(ControlKey(StepReference(Part)), FRigControlValue::Make(StepHeight ? StepHeight->Load() : 0.f));
		for (const FFullBodyLimb& L : Profile->Limbs)
		{
			const FLimbPose Pose = ReadLimb(L);
			const FVector Pole = Pose.Lower.GetLocation() + Pose.Bend(LastBend.FindRef(L.Part)) * (L.Length * .55);
			H->SetControlValue(ControlKey(L.Goal()), FRigControlValue::Make(FEulerTransform(Pose.End)));
			H->SetControlValue(ControlKey(L.Pole()), FRigControlValue::Make(FEulerTransform(FTransform(Pole))));
		}
		for (bool bLeft : {false, true})
		{
			H->SetControlValue(ControlKey(Grip(bLeft)), FRigControlValue::Make(-1.f));
			for (FName Finger : Fingers()) H->SetControlValue(ControlKey(Grip(bLeft, Finger)), FRigControlValue::Make(-1.f));
		}
	}
}

void UFullBodyControlRig::Forward()
{
	URigHierarchy* H = GetHierarchy();
	auto Get = [H](FName N) { return H->GetControlValue(ControlKey(N)); };
	for (const FFullBodyJoint& J : Profile->Joints)
	{
		// Read the evaluated transform, independent of the editor's preferred Euler angles.
		FTransform Local = H->GetLocalTransform(ControlKey(FK(J.Id))) * J.RestLocal;
		const FTransform* Base = IsAdditive() ? Input.Find(J.Id) : nullptr;
		if (J.Id != TEXT("pelvis")) Local.SetLocation((Base ? *Base : J.RestLocal).GetLocation());
		Local.SetScale3D((Base ? *Base : J.RestLocal).GetScale3D());
		if (Hand(J.Part))
		{
			const bool bLeft = Left(J.Part);
			const FName Finger(*J.Id.ToString().LeftChop(5));
			float Curl = Get(Grip(bLeft, Finger)).Get<float>();
			if (Curl < 0) Curl = Get(Grip(bLeft)).Get<float>();
			if (Curl >= 0)
			{
				const double T = FMath::Clamp(Curl, 0.f, 1.f);
				const double Flex = Finger == TEXT("thumb") && !J.Id.ToString().Contains(TEXT("_01_")) ? T*T : T;
				Local.SetRotation(J.RestLocal.GetRotation() * FQuat::MakeFromRotationVector(J.Closed * Flex));
			}
		}
		Local.NormalizeRotation();
		H->SetLocalTransform(BoneKey(J.Bone), Local);
	}
	const double Height = StepHeight ? StepHeight->Load() : 0.;
	const FVector PelvisShift(3.5, 1.2, -2.3);
	const double Balance = BalanceAt(Height) - BalanceAt(Get(StepReference(EFullBodyPart::Body)).Get<float>());
	if (FMath::Abs(Balance) > UE_DOUBLE_SMALL_NUMBER)
	{
		FTransform Pelvis = Bone(TEXT("pelvis"));
		Pelvis.AddToTranslation(PelvisShift * Balance);
		H->SetGlobalTransform(BoneKey(TEXT("pelvis")), Pelvis);
		FTransform Spine = Bone(TEXT("spine_03"));
		Spine.SetRotation(FQuat(FVector::RightVector, -.063 * Balance) * Spine.GetRotation());
		H->SetGlobalTransform(BoneKey(TEXT("spine_03")), Spine);
	}
	for (const FFullBodyLimb& L : Profile->Limbs)
	{
		const double Reference = L.IsArm() ? Height : Get(StepReference(L.Part)).Get<float>();
		const bool bStep = FMath::Abs(Height-Reference) > .001 && !UsesIK(L);
		if (!bStep && !UsesIK(L))
		{
			Reach.Remove(L.Part);
			continue;
		}
		FLimbPose Pose = ReadLimb(L);
		FTransform Goal = bStep ? Pose.End : H->GetGlobalTransform(ControlKey(L.Goal()));
		if (bStep)
		{
			Goal.AddToTranslation((BalanceAt(Reference) - BalanceAt(Height)) * PelvisShift);
			if (!Left(L.Part)) Goal.AddToTranslation(FVector::UpVector * (Height - Reference));
		}
		const FVector Axis = Reference > .001 ? Pose.Bend(L.PoleDirection) : L.PoleDirection;
		const FVector Pole = bStep ? Pose.Lower.GetLocation() + Axis * (L.Length * .55)
			: H->GetGlobalTransform(ControlKey(L.Pole())).GetLocation();
		FReach R = Solve(Pose, Goal, Pole, LastBend.FindRef(L.Part), L.MaxFlexion);
		Reach.Add(L.Part, R);
		if (!R.bPoleSingular) LastBend.Add(L.Part, R.Bend);
		H->SetGlobalTransform(BoneKey(Profile->Joint(L.Upper)->Bone), Pose.Upper);
		H->SetGlobalTransform(BoneKey(Profile->Joint(L.Lower)->Bone), Pose.Lower);
		H->SetGlobalTransform(BoneKey(Profile->Joint(L.End)->Bone), Pose.End);
	}
	Drape();
	for (const FFullBodyHelper& Helper : Profile->Helpers)
	{
		if (!bSolveHelpers)
		{
			const auto Key = BoneKey(Helper.Bone);
			const FTransform* Base = IsAdditive() ? Input.Find(Helper.Bone) : nullptr;
			H->SetLocalTransform(Key, Base ? *Base : H->GetLocalTransform(Key,true));
			continue;
		}
		const FTransform Result = HelperTransform(Helper, *Profile->Joint(Helper.Parent), *Profile->Joint(Helper.Child),
			Bone(Helper.Parent), Bone(Helper.Child), Profile->ScapulaTravelCm);
		H->SetGlobalTransform(BoneKey(Helper.Bone), Result);
	}
	UpdateShapes();
}

bool UFullBodyControlRig::Execute_Internal(const FName& Event)
{
	if (!Ready()) return false;
	if (Event == FRigUnit_InverseExecution::EventName) Inverse();
	else if (Event == FRigUnit_BeginExecution::EventName) Forward();
	return true;
}

void UFullBodyControlRig::SetDesiredLocal(const FFullBodyJoint& J, const FTransform& Local)
{
	const FTransform* Base = IsAdditive() ? Input.Find(J.Id) : nullptr;
	FTransform Delta = Local.GetRelativeTransform(Base ? *Base : J.RestLocal);
	Delta.NormalizeRotation();
	SetControlValue(FK(J.Id), FEulerTransform(Delta), false, {}, true, false, true);
}

void UFullBodyControlRig::SetGoal(const FFullBodyLimb& L, const FTransform& Goal, const FVector& Pole)
{
	SetControlValue(L.Goal(), FEulerTransform(Goal), false, {}, true, false, true);
	SetControlValue(L.Pole(), FEulerTransform(FTransform(Pole)), false, {}, true, false, true);
}

void UFullBodyControlRig::RecordStepHeight(EFullBodyPart Part)
{
	const FName Channel = StepReference(Part);
	if (!Channel.IsNone()) SetControlValue(Channel, StepHeight ? StepHeight->Load() : 0.f, false);
}

void UFullBodyControlRig::Match(const FFullBodyLimb& L, bool bIK)
{
	if (!Ready() || UsesIK(L) == bIK) return;
	const FLimbPose Pose = ReadLimb(L);
	if (bIK)
	{
		const FVector Bend = Pose.Bend(LastBend.FindRef(L.Part));
		SetGoal(L, Pose.End, Pose.Lower.GetLocation() + Bend * (L.Length * .55));
	}
	else
	{
		RecordStepHeight(L.Part);
		for (FName Id : {L.Upper, L.Lower, L.End}) SetDesiredLocal(*Profile->Joint(Id), Bone(Id, true));
	}
	SetControlValue(L.Switch(), bIK, false);
	Evaluate_AnyThread();
}

void UFullBodyControlRig::SetGrip(bool bLeft, float Amount, FName Finger)
{
	if (!Ready() || (!Finger.IsNone() && !Fingers().Contains(Finger))) return;
	SetControlValue(Grip(bLeft, Finger), FMath::Clamp(Amount, -1.f, 1.f), false);
	if (Finger.IsNone())
	{
		for (FName F : Fingers()) SetControlValue(Grip(bLeft, F), -1.f, false);
	}
	Evaluate_AnyThread();
}

TArray<FName> UFullBodyControlRig::Controls(EFullBodyPart Part) const
{
	TArray<FName> Names;
	if (!Profile) return Names;
	for (const FFullBodyJoint& J : Profile->Joints)
		if (Part == EFullBodyPart::All || Part == J.Part) Names.Add(FK(J.Id));
	for (const FFullBodyLimb& L : Profile->Limbs)
		if (Part == EFullBodyPart::All || Part == L.Part) Names.Append({L.Goal(), L.Pole(), L.Switch()});
	for (const auto Group : {EFullBodyPart::Body, EFullBodyPart::LeftLeg, EFullBodyPart::RightLeg})
		if (Part == EFullBodyPart::All || Part == Group) Names.Add(StepReference(Group));
	for (bool bLeft : {true, false})
	{
		if (Part != EFullBodyPart::All && Part != (bLeft ? EFullBodyPart::LeftHand : EFullBodyPart::RightHand)) continue;
		Names.Add(Grip(bLeft));
		for (FName F : Fingers()) Names.Add(Grip(bLeft,F));
	}
	return Names;
}

void UFullBodyControlRig::ResetPart(EFullBodyPart Part)
{
	if (!Ready()) return;
	for (FName Name : Controls(Part))
	{
		SetControlValueImpl(Name, GetHierarchy()->GetControlValue(ControlKey(Name), ERigControlValueType::Initial), false);
	}
	Evaluate_AnyThread();
}

void UFullBodyControlRig::SetGroup(EFullBodyPart Part)
{
	VisiblePart = Part;
	if (Ready()) UpdateShapes();
}

void UFullBodyControlRig::UpdateShapes()
{
#if WITH_EDITOR
	int32 Modes = int32(VisiblePart);
	for (const auto& L : Profile->Limbs) Modes = (Modes << 1) | int32(UsesIK(L));
	if (VisibleModes == Modes) return;
	VisibleModes = Modes;
	URigHierarchy* H = GetHierarchy();
	auto Show = [this](EFullBodyPart P) { return VisiblePart == P || (VisiblePart == EFullBodyPart::All && !Hand(P)); };
	for (const FFullBodyJoint& J : Profile->Joints)
	{
		const FFullBodyLimb* L = Profile->Limb(J.Part);
		const bool bDriven = L && (J.Id == L->Upper || J.Id == L->Lower || J.Id == L->End);
		const bool bOverview = VisiblePart != EFullBodyPart::All ||
			((J.Part != EFullBodyPart::Body || J.Id == TEXT("pelvis") || J.Id == TEXT("spine_03") || J.Id == TEXT("spine_05")) &&
			 (J.Part != EFullBodyPart::Head || J.Id == TEXT("head")));
		H->SetControlVisibility(ControlKey(FK(J.Id)), bOverview && Show(J.Part) && (!bDriven || !UsesIK(*L)));
	}
	for (const FFullBodyLimb& L : Profile->Limbs)
	{
		const bool Visible = Show(L.Part) && UsesIK(L);
		H->SetControlVisibility(ControlKey(L.Goal()), Visible);
		H->SetControlVisibility(ControlKey(L.Pole()), Visible);
	}
#endif
}
