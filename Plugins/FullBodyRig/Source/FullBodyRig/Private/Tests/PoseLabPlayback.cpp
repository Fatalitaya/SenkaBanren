// Development-only, opt-in. Measure presented game frames, including rendering and the surface upload.
#if !UE_BUILD_SHIPPING
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Camera/CameraActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FullBodyRigComponent.h"
#include "GameFramework/PlayerController.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Misc/FileHelper.h"
#include "UnrealClient.h"

namespace FullBodyRig
{
	struct FPlaybackCheck
	{
		FString Label, Motion, Mode = TEXT("Fast"), Folder;
		int32 Count = 2, Rate = 0, Frames = 300, Tick = -90;
		bool bShots = false, bDone = false;
		TArray<TWeakObjectPtr<UFullBodyRigComponent>> CastMembers;
		TArray<TWeakObjectPtr<ACameraActor>> Cameras;
		TArray<double> FrameMs, SurfaceMs;
		double LastTime = 0.;
		TArray<FBox> WristRange;
		TArray<int32> MorphCount;
		FString Rows;

		void End(bool bSuccess)
		{
			bDone = true;
			UE_LOG(LogTemp, Display, TEXT("PoseLab check %s %s"), *Label, bSuccess ? TEXT("PASS") : TEXT("FAIL"));
			FPlatformMisc::RequestExitWithStatus(false, bSuccess ? 0 : 1);
		}

		bool Setup(UWorld* World)
		{
			if (Rate == 24 || Rate == 60)
			{
				FApp::SetFixedDeltaTime(1./Rate);
				FApp::SetUseFixedTimeStep(true);
			}
			for (TActorIterator<ACameraActor> It(World); It; ++It) Cameras.Add(*It);
			TArray<UFullBodyRigComponent*> Sources;
			for (TActorIterator<ASkeletalMeshActor> It(World); It; ++It)
			{
				auto* Surface = It->FindComponentByClass<UFullBodyRigComponent>();
				if (Surface && Surface->Profile) Sources.Add(Surface);
			}
			if (Sources.Num() != 2 || Cameras.Num() < 5) return false;
			Sources.Sort([](const auto& A, const auto& B) { return A.GetOwner()->GetActorLocation().X < B.GetOwner()->GetActorLocation().X; });
			if (Count != 2 && Motion.IsEmpty()) Motion = TEXT("Capoeira");
			if (!Motion.IsEmpty())
			{
				for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
					if (auto* Player = It->GetSequencePlayer()) Player->Stop();
			}
			if (Count == 1)
			{
				if (FParse::Param(FCommandLine::Get(),TEXT("PoseLabYshtola"))) Sources.Swap(0,1);
				auto* Omitted = Sources[1];
				Omitted->UnbindSurface();
				Omitted->SetComponentTickEnabled(false);
				Omitted->GetAttachParent()->SetComponentTickEnabled(false);
				Omitted->GetOwner()->SetActorHiddenInGame(true);
			}
			for (int32 I = 0; I < Count; ++I)
			{
				const int32 Source = I % 2;
				auto* Surface = Sources[Source];
				auto* Mesh = CastChecked<USkeletalMeshComponent>(Surface->GetAttachParent());
				if (I >= 2)
				{
					auto* Actor = World->SpawnActor<ASkeletalMeshActor>();
					Actor->SetActorEnableCollision(false);
					auto* Copy = Actor->GetSkeletalMeshComponent();
					Copy->SetMobility(EComponentMobility::Movable);
					Copy->SetSkeletalMeshAsset(Mesh->GetSkeletalMeshAsset());
					Mesh = Copy;
					Surface = NewObject<UFullBodyRigComponent>(Actor);
					Surface->Profile = Sources[Source]->Profile;
					Surface->MaxIndentationMm = Sources[Source]->MaxIndentationMm;
					Surface->SetupAttachment(Mesh);
					Surface->RegisterComponent();
				}
				if (!Motion.IsEmpty())
				{
					const FString Id = Surface->Profile->Character.ToString();
					const FString Path = FString::Printf(TEXT("/Game/SenkaBanren/Demo/Rig/%s/A_%s_%s.A_%s_%s"), *Id,*Id,*Motion,*Id,*Motion);
					UAnimSequence* Asset = LoadObject<UAnimSequence>(nullptr,*Path);
					if (!Asset) return false;
					Mesh->GetOwner()->SetActorLocation(FVector((I - .5 * (Count-1)) * 94.,0,0));
					Mesh->PlayAnimation(Asset,true);
					Mesh->SetPosition(Asset->GetPlayLength() * I / Count, false);
				}
				Surface->bSelfContact = Mode != TEXT("Off");
				Surface->bFullInspection = Mode == TEXT("Full");
				if (!Surface->IsBound() || Surface->GetSurface().Num() != Surface->Profile->Zones.Num()) return false;
				CastMembers.Add(Surface);
				WristRange.Emplace(ForceInit);
				MorphCount.Add(0);
				UE_LOG(LogTemp,Display,TEXT("PoseLab actor %d %s vertices=%d morphs=%d"),I,*Surface->Profile->Character.ToString(),
					Surface->GetSurface().Num(),Surface->Profile->Morphs.Num());
			}
			Rows = TEXT("frame,seconds,wall_ms,surface_ms,morph_samples,hand_l_x,hand_l_y,hand_l_z\n");
			return true;
		}

		void Report(UWorld* World)
		{
			const auto* Client = World->GetGameViewport();
			const FIntPoint Size = Client && Client->Viewport ? Client->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
			bool bOK = Size == FIntPoint(1920,1080) && FrameMs.Num() == Frames;
			for (int32 I = 0; I < Count; ++I)
			{
				const double MotionCm = WristRange[I].GetSize().Size();
				UE_LOG(LogTemp,Display,TEXT("PoseLab actor %d wrist_range=%.3f cm max_sparse_samples=%d"),I,MotionCm,MorphCount[I]);
				bOK &= MotionCm > 2. && MorphCount[I] > 0;
			}
			FrameMs.Sort();
			SurfaceMs.Sort();
			const int32 Mid = Frames/2, Slow = FMath::FloorToInt(Frames*.95f);
			UE_LOG(LogTemp,Display,TEXT("PoseLab result %s %dx%d n=%d actors=%d mode=%s fixed=%d median=%.3f ms p95=%.3f ms medianFPS=%.2f surface=%.3f ms"),
				*Label,Size.X,Size.Y,Frames,Count,*Mode,Rate,FrameMs[Mid],FrameMs[Slow],1000./FrameMs[Mid],SurfaceMs[Mid]);
			bOK &= FFileHelper::SaveStringToFile(Rows,*(Folder / (Label + TEXT(".csv"))));
			End(bOK);
		}

		void Frame(UWorld* World, ELevelTick, float Delta)
		{
			if (bDone || !World || World->WorldType != EWorldType::Game || !World->GetMapName().EndsWith(TEXT("Lvl_PoseLab"))) return;
			if (Tick == -90 && !Setup(World)) { End(false); return; }
			const double Time = FPlatformTime::Seconds();
			const double Ms = (Time - LastTime)*1000.;
			LastTime = Time;
			if (Tick >= 0 && Tick < Frames)
			{
				double Total = 0.;
				FVector FirstWrist = FVector::ZeroVector;
				int32 Samples = 0;
				for (int32 I = 0; I < Count; ++I)
				{
					const auto* S = CastMembers[I].Get();
					if (!S || !S->IsBound() || S->GetEvaluatedPose().IsEmpty()) { End(false); return; }
					const FName Bone = S->Profile->Character == TEXT("Sphene") ? TEXT("hand_l") : TEXT("hand_r");
					const auto Wrist = S->GetEvaluatedPose()[S->Profile->Joint(Bone)->Index].GetLocation();
					if (Wrist.ContainsNaN()) { End(false); return; }
					if (!I) FirstWrist = Wrist;
					WristRange[I] += Wrist;
					Total += S->GetSurfaceMs();
					Samples += S->GetMorphSamples();
					MorphCount[I] = FMath::Max(MorphCount[I],S->GetMorphSamples());
				}
				FrameMs.Add(Ms);
				SurfaceMs.Add(Total);
				Rows += FString::Printf(TEXT("%d,%.7f,%.5f,%.5f,%d,%.5f,%.5f,%.5f\n"),Tick,Delta,Ms,Total,Samples,FirstWrist.X,FirstWrist.Y,FirstWrist.Z);
			}
			if (Tick >= Frames)
			{
				const int32 Extra = Tick - Frames;
				if (!bShots || Extra >= (Cameras.Num()+1) * 16) { Report(World); return; }
				const int32 Camera = Extra/16 - 1;
				if (Extra%16 == 0 && Camera >= 0 && World->GetFirstPlayerController())
					World->GetFirstPlayerController()->SetViewTarget(Cameras[Camera].Get());
				if (Extra%16 == 12)
				{
					const auto Filename = FString::Printf(TEXT("%s_view%d.png"),*Label,Camera+1);
					FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(Folder / Filename),false,false);
				}
			}
			++Tick;
		}
	};

	static TUniquePtr<FPlaybackCheck> Capture;
	void StartPlaybackCheck()
	{
		FString Run;
		const TCHAR* Args = FCommandLine::Get();
		if (!FParse::Value(Args,TEXT("PoseLabRun="),Run) || Run.IsEmpty() || IsRunningCommandlet()) return;
		Capture = MakeUnique<FPlaybackCheck>();
		Capture->Label = FPaths::MakeValidFileName(Run);
		Capture->Folder = FPaths::ProjectSavedDir() / TEXT("PoseLab/Playback");
		IFileManager::Get().MakeDirectory(*Capture->Folder,true);
		FParse::Value(Args,TEXT("PoseLabMotion="),Capture->Motion);
		FParse::Value(Args,TEXT("PoseLabMode="),Capture->Mode);
		FParse::Value(Args,TEXT("PoseLabActors="),Capture->Count);
		FParse::Value(Args,TEXT("PoseLabRate="),Capture->Rate);
		FParse::Value(Args,TEXT("PoseLabFrames="),Capture->Frames);
		Capture->Count = FMath::Clamp(Capture->Count,1,4);
		Capture->Frames = FMath::Clamp(Capture->Frames,60,10000);
		Capture->bShots = FParse::Param(Args,TEXT("PoseLabShots"));
		FWorldDelegates::OnWorldPostActorTick.AddRaw(Capture.Get(),&FPlaybackCheck::Frame);
	}

	void StopPlaybackCheck()
	{
		if (!Capture) return;
		FWorldDelegates::OnWorldPostActorTick.RemoveAll(Capture.Get());
		Capture.Reset();
	}
}
#endif
