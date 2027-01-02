#include "FullBodyPoseSession.h"

#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "FullBodyRigAuthoring.h"
#include "FullBodyRigComponent.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "UObject/ObjectSaveContext.h"

namespace
{
	using SequenceEditor = ULevelSequenceEditorBlueprintLibrary;

	FControlRigEditMode* EditMode()
	{
		if (IsRunningCommandlet() || !GEditor || IsEngineExitRequested()) return nullptr;
		return static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	}

	UMovieSceneControlRigParameterSection* EditableSection(UMovieSceneControlRigParameterTrack* Track, FFrameNumber Time)
	{
		if (!Track || Track->IsEvalDisabled()) return nullptr;
		UMovieSceneControlRigParameterSection* Result = nullptr;
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (!Section->IsActive() || !Section->GetRange().Contains(Time)) continue;
			if (Section->IsLocked() || Result) return nullptr;
			Result = Cast<UMovieSceneControlRigParameterSection>(Section);
		}
		return Result;
	}
}

FFullBodyPoseSession::FFullBodyPoseSession()
{
	FEditorDelegates::PreBeginPIE.AddRaw(this, &FFullBodyPoseSession::BeforePlay);
	FEditorDelegates::PreSaveWorldWithContext.AddRaw(this, &FFullBodyPoseSession::BeforeSave);
	FWorldDelegates::OnWorldCleanup.AddRaw(this, &FFullBodyPoseSession::OnWorldCleanup);
}

FFullBodyPoseSession::~FFullBodyPoseSession()
{
	FWorldDelegates::OnWorldCleanup.RemoveAll(this);
	FEditorDelegates::PreBeginPIE.RemoveAll(this);
	FEditorDelegates::PreSaveWorldWithContext.RemoveAll(this);
	Release(!IsEngineExitRequested());
}

void FFullBodyPoseSession::BeforePlay(bool) { Stop(); }

void FFullBodyPoseSession::BeforeSave(UWorld* World, FObjectPreSaveContext)
{
	if (Mesh.IsValid() && Mesh->GetWorld() == World) Stop();
}

void FFullBodyPoseSession::OnWorldCleanup(UWorld* World, bool, bool)
{
	if (Mesh.IsValid() && Mesh->GetWorld() == World) Release(false);
}

USkeletalMeshComponent* FFullBodyPoseSession::Selection()
{
	if (!GEditor || GEditor->PlayWorld || !GEditor->GetSelectedActors()) return nullptr;
	for (FSelectionIterator It = GEditor->GetSelectedActorIterator(); It; ++It)
	{
		if (AActor* Actor = Cast<AActor>(*It))
		{
			TInlineComponentArray<USkeletalMeshComponent*> Components(Actor);
			for (auto* Component : Components)
				if (Component->GetSkeletalMeshAsset()) return Component;
		}
	}
	return nullptr;
}

ULevelSequence* FFullBodyPoseSession::CurrentSequence()
{
	return SequenceEditor::GetFocusedLevelSequence();
}

ULevelSequence* FFullBodyPoseSession::CreateSequence(const FString& Directory)
{
	FString Package, Name;
	FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(Directory / TEXT("LS_Pose"), TEXT(""), Package, Name);
	auto* Sequence = SequenceEditor::CreateLevelSequence(FPackageName::GetLongPackagePath(Package), Name);
	if (!Sequence) return nullptr;
	UMovieScene* Scene = Sequence->GetMovieScene();
	Scene->SetDisplayRate(FFrameRate(24,1));
	Scene->SetPlaybackRange(0, Scene->GetTickResolution().AsFrameNumber(4.).Value);
	Scene->SetViewRange(0., 4.1);
	return SequenceEditor::OpenLevelSequence(Sequence) ? Sequence : nullptr;
}

bool FFullBodyPoseSession::Start(USkeletalMeshComponent* Component, bool bLayered)
{
	Stop();
	auto Fail = [this](const FString& Reason)
	{
		Message = Reason;
		Release(false);
		return false;
	};
	if (!IsValid(Component) || !Component->IsRegistered() || !Component->GetOwner() ||
		!GEditor || GEditor->PlayWorld || Component->GetWorld()->IsGameWorld())
		return Fail(TEXT("请在关卡中选择斯菲因或雅修特拉的整合角色。"));
	auto* Data = UFullBodyRigProfile::FindForMesh(Component->GetSkeletalMeshAsset());
	if (!Data || !Data->Definition) return Fail(TEXT("缺少角色配置或 Control Rig，请检查 SK_ 与 RP_ 资产。"));
	FString Reason;
	if (!Data->Validate(Component->GetSkeletalMeshAsset(), Reason)) return Fail(Reason);
	ULevelSequence* Sequence = CurrentSequence();
	if (!Sequence) Sequence = CreateSequence();
	TSharedPtr<ISequencer> Seq = SequenceEditor::GetCurrentSequencer();
	if (!Sequence || !Seq || Seq->GetFocusedMovieSceneSequence() != Sequence || Sequence->GetMovieScene()->IsReadOnly())
		return Fail(TEXT("请打开一个可编辑的关卡序列。"));
	Seq->Pause();
	Mesh = Component;
	Sequencer = Seq;
	bOldPostDisabled = Component->GetDisablePostProcessBlueprint();
	bOldUpdate = Component->GetUpdateAnimationInEditor();

	// Preview overrides live only on a transient sibling, never on the map's saved surface.
	auto* Preview = NewObject<UFullBodyRigComponent>(Component->GetOwner(), NAME_None,
		RF_Transient | RF_DuplicateTransient | RF_TextExportTransient);
	Surface = Preview;
	Preview->Profile = Data;
	for (USceneComponent* Child : Component->GetAttachChildren())
	{
		auto* Existing = Cast<UFullBodyRigComponent>(Child);
		if (!Existing || Existing->Profile != Data) continue;
		Preview->RightFootStep = Existing->RightFootStep;
		Preview->MaxIndentationMm = Existing->MaxIndentationMm;
		Preview->bGarmentFloor = Existing->bGarmentFloor;
		Preview->FloorHeightCm = Existing->FloorHeightCm;
		Preview->bBaseCorrectives = Existing->bBaseCorrectives;
		Preview->bLiveCorrectives = Existing->bLiveCorrectives;
		Preview->bHelpers = Existing->bHelpers;
		Preview->bSelfContact = Existing->bSelfContact;
		break;
	}
	Preview->SetupAttachment(Component);
	Preview->RegisterComponent();
	if (!Preview->BindSurface(Component)) return Fail(Preview->BindingError);
	Component->SetUpdateAnimationInEditor(true);
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("开始全身摆姿")));
		Binding = Seq->GetHandleToObject(Component, false);
		if (!Binding.IsValid()) Binding = Seq->GetHandleToObject(Component->GetOwner());
		Track = UFullBodyRigAuthoring::AddTrack(Sequence, Binding, Component, Data, bLayered);
		if (!Track.IsValid() || Track->GetAllSections().IsEmpty())
			return Fail(TEXT("无法创建控制轨，请检查角色绑定及序列权限。"));
		Rig = Cast<UFullBodyControlRig>(Track->GetControlRig());
		Seq->EmptySelection();
		Seq->SelectSection(Track->GetAllSections()[0]);
		Seq->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
		Seq->ObjectImplicitlyAdded(Rig.Get());
	}
	Seq->ForceEvaluate();
	if (!Rig.IsValid() || !Rig->Ready()) return Fail(TEXT("控制器初始化失败，已恢复角色显示。"));
	Rig->bSolveHelpers = Preview->bHelpers;
	Preview->UpdateStep();
	LastStepCm = Preview->StepHeight->Load();
	if (Rig->StepHeight) Rig->StepHeight->Store(LastStepCm);
	else if (Preview->RightFootStep) Rig->StepHeight = Preview->StepHeight;
	if (!EditMode() && !IsRunningCommandlet())
	{
		GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
		bActivatedMode = true;
	}
	if (auto* Mode = EditMode())
	{
		if (!Mode->GetControlRigs().Contains(Rig.Get()))
			bAddedRig = Mode->AddControlRigObject(Rig.Get(), Seq);
	}
	State.Reset(NewObject<UFullBodyPoseState>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional));
	State->Rig = Rig;
	State->Mesh = Mesh;
	State->Capture();
	Rig->OnManualInput.BindUObject(State.Get(), &UFullBodyPoseState::OnManualInput);
	Select(EFullBodyPart::All);
	Refresh();
	Message = Rig->IsAdditive() ? TEXT("已开启叠加摆姿。切换时间前请插帧。") : TEXT("已开启静止起姿。切换时间前请插帧。");
	return Active();
}

void FFullBodyPoseSession::Release(bool bEvaluate)
{
	EndGrip();
	if (Rig.IsValid()) Rig->OnManualInput.Unbind();
	if (State.IsValid())
	{
		State->Rig.Reset();
		State->Mesh.Reset();
		State.Reset();
	}
	if (Rig.IsValid())
	{
		Rig->bSolveHelpers = true;
		if (Rig->Ready())
		{
			Rig->ClearControlSelection();
			Rig->SetGroup(EFullBodyPart::All);
		}
	}
	if (auto* Mode = EditMode())
	{
		if (bAddedRig && Rig.IsValid()) Mode->RemoveControlRig(Rig.Get());
		if (bActivatedMode && Mode->GetControlRigs().IsEmpty())
			GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
	}
	bAddedRig = bActivatedMode = false;
	if (Surface.IsValid())
	{
		Surface->UnbindSurface();
		Surface->DestroyComponent();
	}
	if (Mesh.IsValid() && Mesh->IsRegistered())
	{
		Mesh->SetDisablePostProcessBlueprint(bOldPostDisabled);
		if (bEvaluate && Sequencer.IsValid() && CurrentSequence() &&
			Sequencer.Pin()->GetFocusedMovieSceneSequence() == CurrentSequence())
			Sequencer.Pin()->ForceEvaluate();
		Mesh->SetUpdateAnimationInEditor(bOldUpdate);
	}
	Group = EFullBodyPart::All;
	Rig.Reset();
	Track.Reset();
	Binding.Invalidate();
	Mesh.Reset();
	Surface.Reset();
	Sequencer.Reset();
}

void FFullBodyPoseSession::Stop()
{
	if (!Mesh.IsValid() && !State.IsValid() && !Surface.IsValid()) return;
	Release(true);
	Message = TEXT("已结束预览，已写入的关键帧保留在序列中。");
}

void FFullBodyPoseSession::Check()
{
	if (bEditing || !State.IsValid()) return;
	auto* Selected = Selection();
	const auto* Sequence = CurrentSequence();
	const auto* Bound = Sequence ? Sequence->GetMovieScene()->FindBinding(Binding) : nullptr;
	if (Surface.IsValid() && !Surface->IsBound())
	{
		FString Reason = Surface->BindingError;
		Stop();
		if (!Reason.IsEmpty()) Message = Reason;
		return;
	}
	if (!Active() || !Track.IsValid() || !Sequencer.IsValid() ||
		!Bound || !Bound->GetTracks().Contains(Track.Get()) || Track->GetControlRig() != Rig.Get() ||
		Track->GetAllSections().IsEmpty() || (Selected && Selected != Mesh.Get()))
	{
		Stop();
		return;
	}
	// A paused level sequence does not necessarily re-evaluate the rig on a
	// sibling actor move. Read the top face even in non-realtime viewports.
	if (Surface->RightFootStep || LastStepCm > 0.f)
	{
		Surface->UpdateStep();
		const float Height = Surface->StepHeight->Load();
		if (!FMath::IsNearlyEqual(Height, LastStepCm, .001f))
		{
			LastStepCm = Height;
			if (Rig->StepHeight) Rig->StepHeight->Store(Height);
			Refresh();
		}
	}
}

void FFullBodyPoseSession::Refresh()
{
	if (!Active() || !Rig->Ready()) return;
	Rig->bSolveHelpers = Surface->bHelpers;
	Rig->Evaluate_AnyThread();
	Mesh->RefreshBoneTransforms();
	if (Surface->IsBound()) Surface->RefreshSurface();
	if (GEditor) GEditor->RedrawLevelEditingViewports();
}

bool FFullBodyPoseSession::Edit(const FString& Description, TFunctionRef<void(UFullBodyControlRig&)> Operation)
{
	Check();
	if (!Active() || !State.IsValid() || bEditing) return false;
	TGuardValue<bool> Guard(bEditing, true);
	const FScopedTransaction Transaction(FText::FromString(Description));
	State->Capture();
	State->Modify();
	Operation(*Rig.Get());
	State->Capture();
	Refresh();
	return true;
}

void FFullBodyPoseSession::BeginGrip()
{
	if (!Active() || Gesture || !State.IsValid()) return;
	Gesture = MakeUnique<FScopedTransaction>(FText::FromString(TEXT("调整手势")));
	State->Capture();
	State->Modify();
}

void FFullBodyPoseSession::ChangeGrip(bool bLeft, FName Finger, float Value)
{
	if (!Active()) return;
	if (!Gesture)
	{
		if (FMath::IsNearlyEqual(Rig->GetControlValue(FullBodyRig::Grip(bLeft, Finger)).Get<float>(), Value)) return;
		Edit(TEXT("调整手势"), [&](UFullBodyControlRig& Target) { Target.SetGrip(bLeft, Value, Finger); });
		return;
	}
	Rig->SetGrip(bLeft, Value, Finger);
	Refresh();
}

void FFullBodyPoseSession::EndGrip()
{
	if (!Gesture) return;
	if (Active() && State.IsValid()) State->Capture();
	Gesture.Reset();
}

bool FFullBodyPoseSession::Switch(EFullBodyPart Part, bool bProtect)
{
	Check();
	if (!Active()) return false;
	const auto* Limb = Rig->Profile->Limb(Part);
	if (!Limb) return false;
	const bool bIK = !Rig->UsesIK(*Limb);
	const auto Time = Sequencer.Pin()->GetLocalTime().Time.RoundToFrame();
	if (bProtect && (!EditableSection(Track.Get(), Time) || CurrentSequence()->GetMovieScene()->IsReadOnly()))
	{
		Message = TEXT("当前时间没有唯一可写的控制区段。");
		return false;
	}
	bool bResult = true;
	const auto Description = bProtect ? TEXT("匹配并插帧切换") : TEXT("匹配 IK / FK");
	if (!Edit(Description, [&](UFullBodyControlRig& Target)
	{
		Target.Match(*Limb, bIK);
		if (bProtect) bResult = Write(Part, true);
	})) return false;
	Select(Part, bIK ? Limb->Goal() : FullBodyRig::FK(Limb->Upper));
	if (!bProtect) Message = TEXT("已匹配当前姿势，未插帧。");
	return bResult;
}

bool FFullBodyPoseSession::Write(EFullBodyPart Part, bool bProtect)
{
	auto Seq = Sequencer.Pin();
	UMovieScene* Scene = CurrentSequence()->GetMovieScene();
	const FFrameNumber Time = Seq->GetLocalTime().Time.RoundToFrame();
	auto* Section = EditableSection(Track.Get(), Time);
	TOptional<FFrameNumber> Protect;
	if (bProtect && Section)
	{
		const FFrameTime DisplayTime = FFrameRate::TransformTime(Time, Scene->GetTickResolution(), Scene->GetDisplayRate());
		const auto Previous = FFrameRate::TransformTime(DisplayTime - FFrameTime(1), Scene->GetDisplayRate(), Scene->GetTickResolution()).RoundToFrame();
		if (Section->GetRange().Contains(Previous)) Protect = Previous;
	}
	if (Scene->IsReadOnly() || !UFullBodyRigAuthoring::Key(Section, Rig.Get(), Part, Time, Protect))
	{
		Message = TEXT("插帧失败，请检查序列是否锁定、区段是否重叠及当前时间。");
		return false;
	}
	Seq->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	Message = Protect ? TEXT("已保护上一帧并插入切换帧。") : TEXT("已写入当前部位的关键帧。");
	return true;
}

bool FFullBodyPoseSession::Insert(EFullBodyPart Part, bool bProtect)
{
	Check();
	if (!Active()) return false;
	const FScopedTransaction Transaction(FText::FromString(TEXT("全身摆姿插帧")));
	return Write(Part, bProtect);
}

void FFullBodyPoseSession::Select(EFullBodyPart Part, FName Control)
{
	if (!Active()) return;
	Group = Part;
	Rig->ClearControlSelection();
	Rig->SetGroup(Part);
	if (!Control.IsNone() && Rig->FindControl(Control)) Rig->SelectControl(Control);
	if (GEditor) GEditor->RedrawLevelEditingViewports();
}

FString FFullBodyPoseSession::Status() const
{
	auto* Component = Active() ? Mesh.Get() : Selection();
	auto* Sequence = CurrentSequence();
	FString Name = Component && Component->GetOwner() ? Component->GetOwner()->GetActorLabel() : TEXT("请在关卡中选择角色");
	if (Component && Component->GetSkeletalMeshAsset())
	{
		const FName Asset = Component->GetSkeletalMeshAsset()->GetFName();
		if (Asset == TEXT("SK_Sphene")) Name = TEXT("斯菲因");
		else if (Asset == TEXT("SK_Yshtola")) Name = TEXT("雅修特拉");
		else Name += TEXT(" · 缺少绑定");
	}
	return Name + TEXT("    /    ") + (Sequence ? Sequence->GetName() : TEXT("开始时新建序列"));
}
