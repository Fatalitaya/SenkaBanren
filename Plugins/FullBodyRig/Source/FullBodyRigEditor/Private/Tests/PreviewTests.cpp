#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRigGizmoActor.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "FullBodyRigComponent.h"
#include "ImageUtils.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "SFullBodyPosePanel.h"
#include "SLevelViewport.h"
#include "Slate/SceneViewport.h"
#include "Tests/AutomationEditorCommon.h"
#include "Widgets/Docking/SDockTab.h"

namespace FullBodyPreview
{
	static FString Folder() { return FPaths::ProjectSavedDir() / TEXT("PoseLab/Preview"); }

	static bool SavePixels(const FString& Label, FIntPoint Size, TArray<FColor>& Data)
	{
		if (Data.IsEmpty() || Data.Num() != Size.X*Size.Y) return false;
		for (FColor& Pixel : Data) Pixel.A = 255;
		TArray64<uint8> PNG;
		FImageUtils::PNGCompressImageArray(Size.X,Size.Y,Data,PNG);
		return FFileHelper::SaveArrayToFile(PNG, *(Folder() / (Label+TEXT(".png"))));
	}

	static USkeletalMeshComponent* Choose(UWorld* World, const FString& Subject)
	{
		for (TActorIterator<ASkeletalMeshActor> It(World); It; ++It)
		{
			auto* Mesh = It->GetSkeletalMeshComponent();
			if (!Mesh->GetSkeletalMeshAsset() || Mesh->GetSkeletalMeshAsset()->GetName() != TEXT("SK_")+Subject) continue;
			GEditor->SelectNone(false,true,false);
			GEditor->SelectActor(*It,true,true);
			return Mesh;
		}
		return nullptr;
	}

	// Drive the native transform notification on consecutive level editor frames.
	// No fixed simulation rate, scene capture, PIE viewport or NullRHI timings.
	class FEditorDrag final : public IAutomationLatentCommand
	{
	public:
		FEditorDrag(FAutomationTestBase& InTest, const FString& Label, const FString& Character, bool bInspect)
			: Test(InTest), Name(Label), Subject(Character), bFull(bInspect) {}

		virtual bool Update() override
		{
			if (Frame == -1)
			{
				if (!Open()) return Close();
				++Frame;
				return false;
			}
			auto& Session = Panel->TestSession();
			if (!Test.TestTrue(TEXT("Preview still bound"), Session.Active())) return Close();
			auto* Rig = Session.Rig.Get();
			const auto& Arm = *Rig->Profile->Limb(EFullBodyPart::LeftArm);
			if (Frame == 2)
			{
				Step = Session.Surface->RightFootStep;
				if (!Test.TestTrue(TEXT("Right-foot platform assigned"),Step.IsValid())) return Close();
				InitialStep = Step->GetActorLocation();
				bOldDirty = Step->GetPackage()->IsDirty();
				InitialFoot = Foot();
				GEditor->SelectNone(false,true,false);
				GEditor->SelectActor(Step.Get(), true, true);
				Test.TestTrue(TEXT("Step is movable"), Step->SetActorLocation(InitialStep + FVector(0,0,18)));
				bMovedStep = true;
			}
			if (Frame == 5)
			{
				Viewport->SetFixedViewportSize(1920,1080);
				Client->SetViewLocation(Session.Mesh->GetComponentLocation()+FVector(0,390,100));
				Client->SetViewRotation(FRotator(-2.,-90.,0.));
				Client->ViewFOV = 50.f;
			}
			if (Frame == 10)
			{
				const FVector Change = Foot() - InitialFoot;
				Test.AddInfo(FString::Printf(TEXT("PoseLab step %s delta %s platform=%.3f surface=%.3f rig=%.3f bone=%s"), *Subject,
					*Change.ToString(),Step->GetActorLocation().Z-InitialStep.Z,Session.Surface->StepHeight->Load(),
					Rig->StepHeight ? Rig->StepHeight->Load() : -1.f,*(Rig->Bone(TEXT("foot_r")).GetLocation()-InitialFoot).ToString()));
				Test.TestTrue(TEXT("Moving a real step updates the evaluated ankle"),
					Change.Equals(FVector(0,0,18), .05));
				RestoreStep();
				Choose(Session.Mesh->GetWorld(), Subject);
			}
			if (Frame == 20)
			{
				Test.TestTrue(TEXT("Step release"), Foot().Equals(InitialFoot,.05));
				TArray<FColor> Pixels;
				Test.TestTrue(TEXT("All control overview"), Viewport->ReadPixels(Pixels) &&
					SavePixels(Name+TEXT("_groups"), Viewport->GetSizeXY(),Pixels));
			}
			if (Frame == 24)
			{
				if (!Rig->UsesIK(Arm) && !Session.Switch(Arm.Part,false))
				{
					Test.AddError(TEXT("Could not match the arm in the live tab"));
					return Close();
				}
				Session.Select(Arm.Part,Arm.Goal());
				Start = Rig->GetControlGlobalTransform(Arm.Goal());
			}
			if (Frame == 44)
			{
				auto* Mode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
				Test.TestTrue(TEXT("Native edit mode displays the selected rig"), Mode && Mode->GetControlRigs().Contains(Rig));
				for (const FName Handle : {Arm.Goal(),Arm.Pole(),FullBodyRig::FK(Arm.Lower)})
				{
					auto* Shape = Mode ? Mode->GetControlShapeFromControlName(Rig, Handle) : nullptr;
					const bool Visible = Shape && !Shape->IsTemporarilyHiddenInEditor() && Shape->IsSelectable();
					Test.TestEqual(*Handle.ToString(), Visible, Handle != FullBodyRig::FK(Arm.Lower));
					if (Shape)
					{
						FVector Center,Extent;
						Shape->GetActorBounds(false,Center,Extent);
						Test.TestTrue(TEXT("Hand and elbow handles scaled to the character"),
							!Visible || (Extent.GetMax() >= 2. && Extent.GetMax() < 15.));
						Test.AddInfo(FString::Printf(TEXT("PoseLab shape %s visible=%d at %s size %s"),
							*Handle.ToString(),Visible,*Center.ToString(),*Extent.ToString()));
					}
				}
				Test.TestTrue(TEXT("Viewport control selection"), Rig->IsControlSelected(Arm.Goal()));
				Test.TestEqual(TEXT("Fixed level viewport size"), Viewport->GetSizeXY(), FIntPoint(1920,1080));
			}
			if (Frame == 50)
			{
				TArray<FColor> Pixels;
				FIntVector Size;
				if (!FSlateApplication::Get().TakeScreenshot(Panel.ToSharedRef(),Pixels,Size) ||
					!SavePixels(Name+TEXT("_panel"),FIntPoint(Size.X,Size.Y),Pixels))
					Test.AddWarning(TEXT("Slate capture unavailable in this window mode"));
			}
			constexpr int32 Warmup = 100, Count = 240;
			const double Now = FPlatformTime::Seconds();
			if (Frame >= Warmup && Frame < Warmup+Count)
			{
				FrameMs.Add((Now-Last)*1000.);
				SurfaceMs.Add(Session.Surface->GetSurfaceMs());
			}
			Last = Now;
			if (Frame > 24 && Frame <= Warmup+Count)
			{
				auto* Surface = Session.Surface.Get();
				const FVector Displayed = Surface->GetEvaluatedPose()[Rig->Profile->Joint(Arm.End)->Index].GetLocation();
				MaxHeld = FMath::Max(MaxHeld,10.*FVector::Dist(Displayed,PreviousGoal));
			}
			if (Frame >= 24 && Frame < Warmup+Count)
			{
				const double Phase = (Frame-24)*UE_TWO_PI/100.;
				FTransform Goal = Start;
				Goal.AddToTranslation(FVector(-16+7*FMath::Sin(Phase),20+7*FMath::Cos(Phase),25+12*FMath::Sin(Phase)));
				const bool Moved = Rig->SetControlGlobalTransform(Arm.Goal(),Goal,true,
					FRigControlModifiedContext(EControlRigSetKey::Never),false);
				if (!Moved)
				{
					Test.AddError(TEXT("Native IK target did not move"));
					return Close();
				}
				Session.Refresh();
				const auto* Surface = Session.Surface.Get();
				if (!Surface || !Surface->IsBound() || Surface->GetEvaluatedPose().IsEmpty())
				{
					Test.AddError(TEXT("Surface stopped responding"));
					return Close();
				}
				const FVector Hand = Surface->GetEvaluatedPose()[Rig->Profile->Joint(Arm.End)->Index].GetLocation();
				Wrist += Hand;
				PreviousGoal = Goal.GetLocation();
				MaxError = FMath::Max(MaxError, 10.*FVector::Dist(Hand, Goal.GetLocation()));
				if (Frame == 25 || Frame == 86)
					Test.AddInfo(FString::Printf(TEXT("PoseLab drag %d goal %s control %s rig %s surface %s step %.3f"),
						Frame,*Goal.GetLocation().ToString(),*Rig->GetControlGlobalTransform(Arm.Goal()).GetLocation().ToString(),
						*Rig->Bone(Arm.End).GetLocation().ToString(),*Hand.ToString(),MaxHeld));
				if (Frame >= Warmup && Frame < Warmup+Count)
					Rows += FString::Printf(TEXT("%d,%.6f,%.6f,%.5f,%.5f,%.5f\n"), Frame-Warmup, FrameMs.Last(),SurfaceMs.Last(), Hand.X,Hand.Y,Hand.Z);
			}
			if (Frame == Warmup+Count)
			{
				FrameMs.Sort();
				SurfaceMs.Sort();
				const auto Size = Viewport->GetSizeXY();
				const double Median = FrameMs[Count/2], FPS = 1000./Median;
				Test.AddInfo(FString::Printf(TEXT("PoseLab preview %s %dx%d n=%d median=%.3f ms p95=%.3f ms medianFPS=%.2f surface=%.3f ms wrist=%.2f cm peak=%.5f mm"),
					*Name,Size.X,Size.Y,Count,Median,FrameMs[Count*95/100],FPS,SurfaceMs[Count/2],Wrist.GetSize().Size(),MaxError));
				Test.TestTrue(TEXT("Actual wrist follows gizmo on evaluated skin"), Wrist.GetSize().Size()>10 && MaxError<=.5);
				Test.TestTrue(TEXT("Unkeyed drag persists through the next editor tick"), MaxHeld<=.5);
				Test.TestTrue(TEXT("Single character normal edit 30 fps"), bFull || FPS >= 30.);
				Test.TestTrue(TEXT("Write editor timing series"), FFileHelper::SaveStringToFile(Rows,*(Folder()/(Name+TEXT(".csv")))));
				TArray<FColor> Pixels;
				Test.TestTrue(TEXT("Viewport screenshot"), Viewport->ReadPixels(Pixels) && SavePixels(Name,Size,Pixels));
				Session.Select(EFullBodyPart::LeftHand);
				Client->SetViewLocation(Session.Mesh->GetComponentTransform().TransformPosition(
					Rig->Bone(TEXT("middle_01_l")).GetLocation())+FVector(0,54,18));
				Client->SetViewRotation(FRotator(-18., -90.,0.));
				Client->ViewFOV = 38.f;
			}
			if (Frame == Warmup+Count+12)
			{
				TArray<FColor> Pixels;
				Test.TestTrue(TEXT("Finger group screenshot"), Viewport->ReadPixels(Pixels) &&
					SavePixels(Name+TEXT("_hand"),Viewport->GetSizeXY(),Pixels));
				return Close();
			}
			++Frame;
			return false;
		}

	private:
		FAutomationTestBase& Test;
		FString Name, Subject, Rows = TEXT("frame,wall_ms,surface_ms,x_cm,y_cm,z_cm\n");
		bool bFull;
		int32 Frame = -1;
		TSharedPtr<SFullBodyPosePanel> Panel;
		TSharedPtr<SDockTab> Tab;
		TSharedPtr<FSceneViewport> Viewport;
		FLevelEditorViewportClient* Client = nullptr;
		FVector OldView;
		FRotator OldRotation;
		float OldFov = 0;
		TArray<double> FrameMs, SurfaceMs;
		double Last = 0., MaxError = 0.;
		double MaxHeld = 0.;
		FVector PreviousGoal = FVector::ZeroVector;
		FBox Wrist = FBox(ForceInit);
		FTransform Start;
		TWeakObjectPtr<ULevelSequence> Sequence;
		TArray<TWeakObjectPtr<ASkeletalMeshActor>> Hidden;
		TWeakObjectPtr<AActor> Step;
		FVector InitialStep, InitialFoot;
		bool bMovedStep = false, bOldDirty = false;

		FVector Foot() const
		{
			const auto& Session = Panel->TestSession();
			return Session.Surface->GetEvaluatedPose()[Session.Rig->Profile->Joint(TEXT("foot_r"))->Index].GetLocation();
		}

		void RestoreStep()
		{
			if (!bMovedStep || !Step.IsValid()) return;
			Step->SetActorLocation(InitialStep);
			Step->GetPackage()->SetDirtyFlag(bOldDirty);
			bMovedStep = false;
		}

		bool Open()
		{
			auto& Module = FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
			auto Level = Module.GetFirstActiveLevelViewport();
			if (!Test.TestTrue(TEXT("Level editor active"), Level.IsValid())) return false;
			Viewport = Level->GetSharedActiveViewport();
			if (!Test.TestTrue(TEXT("Scene viewport"), Viewport.IsValid())) return false;
			Client = &Level->GetLevelViewportClient();
			OldView = Client->GetViewLocation();
			OldRotation = Client->GetViewRotation();
			OldFov = Client->ViewFOV;
			Client->AddRealtimeOverride(true, FText::FromString(TEXT("FullBodyRig QA")));
			Tab = FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("FullBodyPose")));
			if (!Test.TestTrue(TEXT("Real designer tab"), Tab.IsValid())) return false;
			Panel = StaticCastSharedRef<SFullBodyPosePanel>(Tab->GetContent());
			auto& Session = Panel->TestSession();
			auto* Mesh = Choose(GEditor->GetEditorWorldContext().World(), Subject);
			if (!Test.TestNotNull(TEXT("Pose Lab actor"), Mesh)) return false;
			for (TActorIterator<ASkeletalMeshActor> It(Mesh->GetWorld()); It; ++It)
			{
				if (*It != Mesh->GetOwner() && !It->IsTemporarilyHiddenInEditor())
				{
					Hidden.Add(*It);
					It->SetIsTemporarilyHiddenInEditor(true);
				}
			}
			Sequence = Session.CreateSequence(TEXT("/PoseLabViewport"));
			if (!Test.TestTrue(TEXT("Temporary sequencer"), Sequence.IsValid()) ||
				!Test.TestTrue(TEXT("Start layered preview"), Session.Start(Mesh,true))) return false;
			Session.Surface->bFullInspection = bFull;
			return true;
		}

		bool Close()
		{
			RestoreStep();
			if (Panel) Panel->TestSession().Stop();
			for (auto Actor : Hidden)
				if (Actor.IsValid()) Actor->SetIsTemporarilyHiddenInEditor(false);
			if (Sequence.IsValid())
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
				Sequence->GetPackage()->SetDirtyFlag(false);
			}
			if (Tab) Tab->RequestCloseTab();
			if (Client)
			{
				Viewport->SetFixedViewportSize(0,0);
				Client->SetViewLocation(OldView);
				Client->SetViewRotation(OldRotation);
				Client->ViewFOV = OldFov;
				Client->RemoveRealtimeOverride(FText::FromString(TEXT("FullBodyRig QA")));
			}
			GEditor->SelectNone(true,true,false);
			return true;
		}
	};

	class FCheckPlay final : public IAutomationLatentCommand
	{
	public:
		FCheckPlay(FAutomationTestBase& Ref, bool bEnding) : Test(Ref), bEnd(bEnding) {}
		virtual bool Update() override
		{
			if (Start == 0.) Start = FPlatformTime::Seconds();
			const bool bTimeout = FPlatformTime::Seconds()-Start > 70.;
			UWorld* World = GEditor->PlayWorld;
			if (bTimeout)
			{
				Test.AddError(bEnd ? TEXT("PIE did not close") : TEXT("PIE did not start or play"));
				return true;
			}
			if (bEnd) return World == nullptr;
			if (!World || !World->HasBegunPlay()) return false;
			if (World->WorldType != EWorldType::PIE || !World->GetMapName().EndsWith(TEXT("Lvl_PoseLab")))
			{
				Test.AddError(TEXT("Unexpected PIE world"));
				return true;
			}
			if (LastFrame == GFrameCounter) return false;
			LastFrame = GFrameCounter;
			for (TActorIterator<ASkeletalMeshActor> It(World); It; ++It)
			{
				auto* Surface = It->FindComponentByClass<UFullBodyRigComponent>();
				if (!Surface || !Surface->IsBound() || !Surface->Profile || Surface->GetEvaluatedPose().IsEmpty()) continue;
				const int32 Id = Surface->Profile->Character == TEXT("Sphene") ? 0 : 1;
				const int32 Joint = Surface->Profile->Joint(Id ? TEXT("hand_r") : TEXT("hand_l"))->Index;
				Range[Id] += Surface->GetEvaluatedPose()[Joint].GetTranslation();
				Morphs[Id] = FMath::Max(Surface->GetMorphSamples(),Morphs[Id]);
				Frames[Id]++;
			}
			if (World->GetTimeSeconds() < 4.4) return false;
			for (int32 I = 0; I < 2; ++I)
			{
				const double Reach = Range[I].GetSize().Size();
				Test.AddInfo(FString::Printf(TEXT("PoseLab PIE actor %d frames=%d wrist=%.4f cm sparse=%d"), I, Frames[I], Reach, Morphs[I]));
				Test.TestTrue(TEXT("PIE surface and sequencer"), Frames[I]>30 && Range[I].IsValid && Reach>10. && Morphs[I]>0);
			}
			return true;
		}
	private:
		FAutomationTestBase& Test;
		bool bEnd;
		double Start = 0.;
		uint64 LastFrame = 0;
		int32 Frames[2]{}, Morphs[2]{};
		FBox Range[2]{FBox(ForceInit), FBox(ForceInit)};
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyPreviewTest, "Plugins.FullBodyRig.Editor.Viewport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFullBodyPreviewTest::RunTest(const FString& Parameters)
{
	using namespace FullBodyPreview;
	FString Run;
	if (!FParse::Value(FCommandLine::Get(),TEXT("FullBodyPreview="),Run))
	{
		AddInfo(TEXT("Opt in with -FullBodyPreview=RunName on Lvl_PoseLab."));
		return true;
	}
	auto* World = GEditor->GetEditorWorldContext().World();
	if (!World || World->GetPackage()->GetName() != TEXT("/Game/SenkaBanren/Demo/Lvl_PoseLab") || GEditor->PlayWorld)
	{
		AddError(TEXT("This test requires an idle editor on Lvl_PoseLab."));
		return false;
	}
	Run = FPaths::MakeValidFileName(Run);
	IFileManager::Get().MakeDirectory(*Folder(),true);
	FPackageName::RegisterMountPoint(TEXT("/PoseLabViewport/"), Folder()+TEXT("/"));
	if (!FParse::Param(FCommandLine::Get(), TEXT("PoseLabPIEOnly")))
	{
		for (const FString& Id : {FString(TEXT("Sphene")),FString(TEXT("Yshtola"))})
		for (const bool bFull : {false,true})
		{
			const FString Name = Run+TEXT("_")+Id+(bFull ? TEXT("_Full") : TEXT("_Fast"));
			ADD_LATENT_AUTOMATION_COMMAND(FEditorDrag(*this,Name,Id,bFull));
			if (FParse::Param(FCommandLine::Get(), TEXT("PoseLabFirstOnly"))) return true;
		}
	}
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlay(*this,false));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlay(*this,true));
	return true;
}
#endif
