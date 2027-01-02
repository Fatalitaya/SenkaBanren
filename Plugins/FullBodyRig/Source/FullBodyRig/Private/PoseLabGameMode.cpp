#include "PoseLabGameMode.h"

#include "Camera/CameraActor.h"
#include "Components/InputComponent.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"

APoseLabGameMode::APoseLabGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = APoseLabPlayerController::StaticClass();
}

void APoseLabPlayerController::SetViewTarget(AActor* Target, FViewTargetTransitionParams Params)
{
	Super::SetViewTarget(Target, Params);
	if (!GetWorld()) return;
	// Isolate the nearer silhouette in each side view. This changes only this player's view.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const bool bSphene = It->ActorHasTag(TEXT("PoseLab.Sphene"));
		const bool bYshtola = It->ActorHasTag(TEXT("PoseLab.Yshtola"));
		if (!bSphene && !bYshtola) continue;
		const bool bHide = Target && ((bYshtola && Target->ActorHasTag(TEXT("PoseLab.View3"))) ||
			(bSphene && Target->ActorHasTag(TEXT("PoseLab.View4"))));
		if (bHide) HiddenActors.AddUnique(*It);
		else HiddenActors.Remove(*It);
	}
}

void APoseLabPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;
	for (const FKey& Key : {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five})
		InputComponent->BindKey(Key,IE_Pressed,this,&APoseLabPlayerController::View);
	InputComponent->BindKey(EKeys::SpaceBar,IE_Pressed,this,&APoseLabPlayerController::TogglePlayback);
}

void APoseLabPlayerController::View(FKey Key)
{
	const int32 Id = Key == EKeys::One ? 1 : Key == EKeys::Two ? 2 : Key == EKeys::Three ? 3 : Key == EKeys::Four ? 4 : 5;
	const FName Tag(*FString::Printf(TEXT("PoseLab.View%d"),Id));
	for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(Tag)) { SetViewTarget(*It); break; }
	}
}

void APoseLabPlayerController::TogglePlayback()
{
	for (TActorIterator<ALevelSequenceActor> It(GetWorld()); It; ++It)
	{
		if (auto* SequencePlayer = It->GetSequencePlayer())
		{
			if (SequencePlayer->IsPlaying()) SequencePlayer->Pause();
			else SequencePlayer->Play();
		}
	}
}
