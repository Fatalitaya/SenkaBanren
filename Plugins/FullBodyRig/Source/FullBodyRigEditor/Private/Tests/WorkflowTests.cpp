#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Framework/Docking/TabManager.h"
#include "FullBodyPoseAsset.h"
#include "FullBodyPoseSession.h"
#include "FullBodyRigAuthoring.h"
#include "FullBodyRigComponent.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "UObject/SavePackage.h"
#include "Widgets/Docking/SDockTab.h"

namespace FullBodyWorkflow
{
	using Part = EFullBodyPart;
	using Editor = ULevelSequenceEditorBlueprintLibrary;

	static USkeletalMeshComponent* Select(UWorld* World, FName Asset)
	{
		for (TActorIterator<ASkeletalMeshActor> It(World); It; ++It)
		{
			auto* Mesh = It->GetSkeletalMeshComponent();
			if (!Mesh || !Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetFName() != Asset) continue;
			GEditor->SelectNone(false,true,false);
			GEditor->SelectActor(*It, true, true);
			return Mesh;
		}
		return nullptr;
	}

	static void Seek(ISequencer& Seq, int32 Frame)
	{
		UMovieScene* Scene = Seq.GetFocusedMovieSceneSequence()->GetMovieScene();
		Seq.SetLocalTimeDirectly(FFrameRate::TransformTime(FFrameTime(Frame), Scene->GetDisplayRate(), Scene->GetTickResolution()));
		Seq.ForceEvaluate();
	}

	static FTransform At(USkeletalMeshComponent* Mesh, FName Bone)
	{
		Mesh->RefreshBoneTransforms();
		return Mesh->GetSocketTransform(Bone, RTS_Component);
	}

	static bool Save(ULevelSequence* Seq)
	{
		auto* Package = Seq->GetOutermost();
		const auto File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Seq, *File, Args);
	}
}

// Explicit opt-in: creates no assets in Content and never switches a user's open map.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyWorkflowTest, "Plugins.FullBodyRig.Editor.Workflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFullBodyWorkflowTest::RunTest(const FString& Parameters)
{
	using namespace FullBodyWorkflow;
	FString Operation;
	if (!FParse::Value(FCommandLine::Get(), TEXT("FullBodyWorkflow="), Operation))
	{
		AddInfo(TEXT("Opt in on Lvl_PoseLab with -FullBodyWorkflow=Write or Read."));
		return true;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World || World->GetPackage()->GetName() != TEXT("/Game/SenkaBanren/Demo/Lvl_PoseLab"))
	{
		AddError(TEXT("Open the pose lab before requesting the workflow test."));
		return false;
	}
	const FString Root = TEXT("/PoseLabQA/");
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("PoseLab/Workflow/");
	IFileManager::Get().MakeDirectory(*Folder,true);
	FPackageName::RegisterMountPoint(Root, Folder);
	const FString Manifest = Folder / TEXT("last.txt");
	auto Tab = FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("FullBodyPose")));
	if (!TestTrue(TEXT("Open designer tab"), Tab.IsValid())) return false;

	FFullBodyPoseSession Session;
	const FName Wrist(TEXT("hand_l"));
	const FName Finger(TEXT("index_02_r"));
	auto* A = Select(World, TEXT("SK_Sphene"));
	if (!TestNotNull(TEXT("Select Sphene"), A) || !TestTrue(TEXT("Panel resolves actor"), Session.Selection() == A)) return false;
	const bool bWasVisible = A->IsVisible(), bUpdate = A->GetUpdateAnimationInEditor(), bPost = A->GetDisablePostProcessBlueprint();
	const auto OldTick = A->VisibilityBasedAnimTickOption;
	const int32 OldLOD = A->GetForcedLOD();
	if (Operation == TEXT("Read"))
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Manifest) || Lines.Num() < 4) { AddError(TEXT("No saved workflow")); return false; }
		auto* Sequence = LoadObject<ULevelSequence>(nullptr,*Lines[0]);
		auto* Pose = LoadObject<UFullBodyPoseAsset>(nullptr,*Lines[1]);
		if (!TestNotNull(TEXT("Reopen partial pose"), Pose) || !TestNotNull(TEXT("Reopen sequence"), Sequence) ||
			!TestTrue(TEXT("Open in Sequencer"), Editor::OpenLevelSequence(Sequence))) return false;
		auto Seq = Editor::GetCurrentSequencer();
		if (!TestTrue(TEXT("Reopen Sequencer"), Seq.IsValid())) return false;
		Seek(*Seq, 22);
		Seek(*Seq, 12);
		FTransform Expected;
		Expected.InitFromString(Lines[2]);
		const FTransform Hand = At(A, Wrist);
		AddInfo(FString::Printf(TEXT("PoseLab reopen hand %s expected %s"), *Hand.ToString(), *Lines[2]));
		TestTrue(TEXT("Reopened hand within 0.5 mm"), Hand.Equals(Expected,.05));
		auto* B = Select(World, TEXT("SK_Yshtola"));
		if (!TestNotNull(TEXT("Second actor"), B)) return false;
		Expected.InitFromString(Lines[3]);
		TestTrue(TEXT("Reopened finger"), At(B,Finger).Equals(Expected,.05));
		TestEqual(TEXT("Both actors"), std::as_const(*Sequence->GetMovieScene()).GetBindings().Num(), 2);
		if (!TestTrue(TEXT("Resume existing static track"), Session.Start(B,false))) return false;
		Seek(*Seq, 12);
		TestTrue(TEXT("Cross-character pose survives reload"), Pose->Apply(Session.Rig.Get(),Part::RightHand,true, .5f));
		Session.Stop();
		Editor::CloseLevelSequence();
		Tab->RequestCloseTab();
		return !HasAnyErrors();
	}
	if (Operation != TEXT("Write")) { AddError(TEXT("Expected Write or Read")); return false; }
	const FString Directory = Root / (TEXT("Run_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
	auto* Sequence = Session.CreateSequence(Directory);
	auto Seq = Editor::GetCurrentSequencer();
	if (!TestNotNull(TEXT("Blank Level Sequence"), Sequence) || !TestTrue(TEXT("Sequencer"), Seq.IsValid())) return false;
	auto* Scene = Sequence->GetMovieScene();
	TestEqual(TEXT("Blank"),std::as_const(*Scene).GetBindings().Num(),0);
	const FGuid ABinding = Seq->GetHandleToObject(A->GetOwner());
	auto* Animation = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/SenkaBanren/Demo/Rig/Sphene/A_Sphene_Capoeira.A_Sphene_Capoeira"));
	auto* Source = Scene->AddTrack<UMovieSceneSkeletalAnimationTrack>(ABinding);
	if (!TestNotNull(TEXT("Animation track"), Source) || !TestNotNull(TEXT("Capoeira"), Animation)) return false;
	auto* Clip = Source->AddNewAnimation(0, Animation);
	if (!TestNotNull(TEXT("Animation section"), Clip)) return false;
	const auto Range = Clip->GetRange();
	Seq->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	Seek(*Seq, 11);
	const FTransform Before = At(A,Wrist);
	Seek(*Seq, 12);
	const FTransform Animated = At(A,Wrist);
	TestTrue(TEXT("Source animated"), !Before.Equals(Animated,.001));
	const bool bAnimatedUpdate = A->GetUpdateAnimationInEditor();
	const auto AnimatedTick = A->VisibilityBasedAnimTickOption;
	if (!TestTrue(TEXT("Initial preview"), Session.Start(A,true))) return false;
	GEditor->UndoTransaction();
	Session.Check();
	if (!TestFalse(TEXT("Undo start ends preview"),Session.Active())) return false;
	TestTrue(TEXT("Undo start restores mesh"), A->IsMaterialSectionShown(0,0) && A->IsVisible()==bWasVisible);
	TestEqual(TEXT("Undo start restores animation update"), A->GetUpdateAnimationInEditor(), bAnimatedUpdate);
	TestTrue(TEXT("Undo start retains source track"), Scene->FindBinding(ABinding) && Scene->FindBinding(ABinding)->GetTracks().Contains(Source));
	Seek(*Seq, 12);
	if (!TestTrue(TEXT("Start layered preview"), Session.Start(A,true)))
	{
		AddError(Session.Message);
		return false;
	}
	if (!TestTrue(TEXT("Preview geometry replaces the source with the rig host visible"),
		Session.Surface->IsBound() && A->IsVisible() && !A->IsMaterialSectionShown(0,0))) return false;
	Seek(*Seq, 12);
	TestTrue(TEXT("No offset on creation"), At(A,Wrist).Equals(Animated,.05));
	auto* Rig = Session.Rig.Get();
	const auto& Arm = *Rig->Profile->Limb(Part::LeftArm);
	AddInfo(FString::Printf(TEXT("PoseLab source %s created %s rig %s"), *Animated.ToString(), *At(A,Wrist).ToString(), *Rig->Bone(Wrist).ToString()));
	auto* Section = CastChecked<UMovieSceneControlRigParameterSection>(Session.Track->GetAllSections()[0]);
	auto* Mode = Section->GetBoolParameterNamesAndCurves().FindByPredicate([&](const auto& C) { return C.ParameterName == Arm.Switch(); });
	if (!TestNotNull(TEXT("IK mode curve"), Mode)) return false;
	if (!TestTrue(TEXT("Unkeyed match"), Session.Switch(Part::LeftArm,false))) return false;
	TestTrue(TEXT("IK enabled"), Rig->UsesIK(Arm));
	TestTrue(TEXT("Unkeyed hand matched"), At(A,Wrist).Equals(Animated,.05));
	TestEqual(TEXT("Unkeyed switch adds no keys"), Mode->ParameterCurve.GetData().GetTimes().Num(),0);
	const FTransform Matched = Rig->GetControlGlobalTransform(Arm.Goal());
	FTransform Shifted = Matched;
	{
		const FScopedTransaction Drag(FText::FromString(TEXT("拖动手腕")));
		for (int32 I = 0; I < 3; ++I)
		{
			Shifted.AddToTranslation(FVector(0,1,2));
			TestTrue(TEXT("Drag absolute gizmo"),Rig->SetControlGlobalTransform(Arm.Goal(),Shifted,true,
				FRigControlModifiedContext(EControlRigSetKey::Never),true));
			Session.Refresh();
		}
	}
	TestTrue(TEXT("Last gizmo position"),Rig->GetControlGlobalTransform(Arm.Goal()).Equals(Shifted,.001));
	GEditor->UndoTransaction();
	if (!TestTrue(TEXT("Undo one unkeyed drag"),Session.Active() && Rig->UsesIK(Arm) &&
		Rig->GetControlGlobalTransform(Arm.Goal()).Equals(Matched,.001))) return false;
	GEditor->RedoTransaction();
	if (!TestTrue(TEXT("Redo last drag position"),Session.Active() && Rig->UsesIK(Arm) &&
		Rig->GetControlGlobalTransform(Arm.Goal()).Equals(Shifted,.001))) return false;
	GEditor->UndoTransaction();
	GEditor->UndoTransaction();
	if (!TestTrue(TEXT("Rig remains after undoing two edits"), Session.Active())) return false;
	TestFalse(TEXT("Undo layer switch"), Rig->UsesIK(Arm));
	if (Rig->UsesIK(Arm)) Rig->Match(Arm,false);
	if (!TestTrue(TEXT("Protected switch"), Session.Switch(Part::LeftArm,true))) return false;
	TestEqual(TEXT("Two switch keys"), Mode->ParameterCurve.GetData().GetTimes().Num(),2);
	TestTrue(TEXT("Protected match preserves palm"),At(A,Wrist).Equals(Animated,.05));
	const FVector GoalShift(0,3.,5.);
	FTransform Target = Rig->Bone(Wrist);
	Target.AddToTranslation(GoalShift);
	Session.Edit(TEXT("调整手腕"), [&](UFullBodyControlRig& R) {
		R.SetGoal(Arm, Target, R.GetControlGlobalTransform(Arm.Pole()).GetLocation());
	});
	TestTrue(TEXT("Edit reaches preview mesh"), !At(A,Wrist).Equals(Animated,.05));
	TestTrue(TEXT("Translate without rotating palm"),At(A,Wrist).GetRotation().Equals(Animated.GetRotation(),1.e-4));
	TestTrue(TEXT("Insert selected arm"), Session.Insert(Part::LeftArm));
	Session.Edit(TEXT("左手握拳"), [](UFullBodyControlRig& R) { R.SetGrip(true,1); });
	Session.BeginGrip();
	Session.ChangeGrip(true,TEXT("index"),.1f);
	Session.ChangeGrip(true,TEXT("index"),.8f);
	Session.EndGrip();
	GEditor->UndoTransaction();
	TestEqual(TEXT("Slider drag is one undo"),Rig->GetControlValue(FullBodyRig::Grip(true,TEXT("index"))).Get<float>(),-1.f);
	auto* SavedPose = UFullBodyRigAuthoring::SavePose(Rig,Part::LeftHand,TEXT("Pose_Workflow"),Directory);
	if (!TestNotNull(TEXT("Saved partial pose"),SavedPose)) return false;
	TestTrue(TEXT("Insert hand"),Session.Insert(Part::LeftHand));
	const auto Authored = At(A,Wrist);
	TestTrue(TEXT("Undo finger keeps palm twist"),Authored.GetRotation().Equals(Animated.GetRotation(),1.e-4));
	Seek(*Seq,11);
	TestTrue(TEXT("Prior frame untouched"),At(A,Wrist).Equals(Before,.05));
	Seek(*Seq,12);
	const auto Keyed = At(A,Wrist);
	TestTrue(TEXT("Drag and replay agree"),Keyed.Equals(Authored,.05));
	TestTrue(TEXT("Key protects palm spin"),Keyed.GetRotation().Equals(Animated.GetRotation(),1.e-4));
	TestTrue(TEXT("Keyed arm moved"),!Keyed.Equals(Animated,.05));
	AddInfo(FString::Printf(TEXT("PoseLab drag %s keyed %s"), *Authored.ToString(), *Keyed.ToString()));
	auto* B = Select(World,TEXT("SK_Yshtola"));
	Session.Check();
	TestFalse(TEXT("Selecting another actor stops preview"),Session.Active());
	Session.Stop();
	AddInfo(FString::Printf(TEXT("PoseLab flags initial / animation / restored update %d %d %d tick %d %d %d"),
		bUpdate,bAnimatedUpdate,A->GetUpdateAnimationInEditor(),int32(OldTick),int32(AnimatedTick),int32(A->VisibilityBasedAnimTickOption)));
	TestEqual(TEXT("Restore source visibility"),A->IsVisible(),bWasVisible);
	TestTrue(TEXT("Restore source materials"),A->IsMaterialSectionShown(0,0));
	TestEqual(TEXT("Restore LOD"),A->GetForcedLOD(),OldLOD);
	TestTrue(TEXT("Restore tick"),A->VisibilityBasedAnimTickOption==AnimatedTick);
	TestEqual(TEXT("Restore physics"),A->GetDisablePostProcessBlueprint(),bPost);
	TestEqual(TEXT("Restore update"),A->GetUpdateAnimationInEditor(),bAnimatedUpdate);
	if (!TestNotNull(TEXT("Select Yshtola"),B) || !TestTrue(TEXT("Start static"),Session.Start(B,false))) return false;
	Seek(*Seq,12);
	const FTransform Open = At(B,Finger);
	bool Applied = false;
	Session.Edit(TEXT("镜像跨角色复用"), [&](UFullBodyControlRig& R){ Applied = SavedPose->Apply(&R,Part::RightHand,true,.75f); });
	TestTrue(TEXT("Applied to opposite hand"),Applied && !Open.Equals(At(B,Finger),.001));
	TestTrue(TEXT("Key opposite hand"),Session.Insert(Part::RightHand));
	Seek(*Seq,24);
	Seek(*Seq,12);
	const auto Fist = At(B,Finger);
	TestTrue(TEXT("Finger plays back"),!Fist.Equals(Open,.001));
	Session.Stop();
	TestTrue(TEXT("Original clip and duration remain"),Source->GetAllSections().Contains(Clip) && Clip->GetRange() == Range);
	TestTrue(TEXT("Persist sequence"), Save(Sequence));
	const TArray<FString> Lines{Sequence->GetPathName(),SavedPose->GetPathName(),Keyed.ToString(),Fist.ToString()};
	TestTrue(TEXT("Write test fixture"),FFileHelper::SaveStringArrayToFile(Lines,*Manifest));
	Editor::CloseLevelSequence();
	Tab->RequestCloseTab();
	return !HasAnyErrors();
}
#endif
