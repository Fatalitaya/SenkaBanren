#include "AdventureSceneDirector.h"
#include "AdventureStorySubsystem.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "Sound/SoundBase.h"

AAdventureSceneDirector::AAdventureSceneDirector()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AAdventureSceneDirector::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!Definition || GetLevel() != GetWorld()->PersistentLevel || !GetWorld()->IsGameWorld()) return;
	if (auto* Journey = UGameInstance::GetSubsystem<UAdventureStorySubsystem>(GetGameInstance()))
		Journey->Register(this);
}

bool AAdventureSceneDirector::Supports(const FAdventureBeat& Beat) const
{
	if (Beat.ShotId.IsNone() && Beat.Cue == EAdventureCue::None) return true;
	const auto Shot = Definition->Shots.FindRef(Beat.ShotId.IsNone() ? Definition->DefaultShot : Beat.ShotId);
	const auto* Film = Shot.LoadSynchronous();
	if (!Film || (!Beat.Shot.IsNull() && Film != Beat.Shot.Get())) return false;
	const auto* Movie = Film->GetMovieScene();
	return Beat.Cue == EAdventureCue::None || (Movie && Movie->GetPlaybackRange().Contains(
		FFrameRate::TransformTime(FFrameTime(Beat.SequenceFrame), Movie->GetDisplayRate(), Movie->GetTickResolution()).FloorToFrame()));
}

ULevelSequencePlayer* AAdventureSceneDirector::SelectShot(FName Id)
{
	auto* Film = Definition->Shots.FindRef(Id.IsNone() ? Definition->DefaultShot : Id).LoadSynchronous();
	if (!Film) return nullptr;
	if (Active && Active->GetSequence() == Film) return Active;
	if (Active) Active->Stop();
	if (SequenceActor) SequenceActor->Destroy();
	FMovieSceneSequencePlaybackSettings Settings;
	Settings.bPauseAtEnd = true;
	ALevelSequenceActor* OwnerActor = nullptr;
	Active = ULevelSequencePlayer::CreateLevelSequencePlayer(this, Film, Settings, OwnerActor);
	SequenceActor = OwnerActor;
	return Active;
}

void AAdventureSceneDirector::Pose(const UAdventureCharacter& Person, const FAdventureState& State, EAdventurePlayback Mode)
{
	const FName Id = Person.CharacterId;
	auto* Actor = Characters.FindRef(Id).Get();
	if (!Actor)
	{
		auto* ActorClass = Person.DefaultActorClass.LoadSynchronous();
		if (!ActorClass) return;
		Actor = GetWorld()->SpawnActor<AActor>(ActorClass, GetActorTransform());
		if (!Actor) return;
		Characters.Add(Id, Actor);
	}
	const auto* Status = State.Characters.Find(Id);
	if (!Status) return;
	Actor->SetActorHiddenInGame(!Status->bVisible);
	const FRotator Base = Rest.FindOrAdd(Id, Actor->GetActorRotation());
	Actor->SetActorRotation(Base + Person.Poses.FindRef(Status->Pose));
	auto* Mesh = Actor->FindComponentByClass<USkeletalMeshComponent>();
	if (!Mesh) return;
	if (auto* Action = Person.Actions.FindRef(Status->Action).LoadSynchronous())
	{
		if (!Mesh->GetSingleNodeInstance() || Mesh->GetSingleNodeInstance()->GetCurrentAsset() != Action) Mesh->PlayAnimation(Action, true);
		if (Mode == EAdventurePlayback::Restore) Mesh->SetPosition(State.AnimationTimes.FindRef(Id), false);
	}
	if (auto* Montage = Person.GetEmotionMontage(Status->Emotion).LoadSynchronous())
	{
		if (auto* Anim = Mesh->GetAnimInstance())
		{
			const float Time = Mode == EAdventurePlayback::Restore ? State.AnimationTimes.FindRef(Id) : 0.f;
			if (!Anim->Montage_IsPlaying(Montage)) Anim->Montage_Play(Montage, 1.f, EMontagePlayReturnType::MontageLength, Time);
		}
	}
	Mesh->bPauseAnims = !Status->bActive;
}

ULevelSequencePlayer* AAdventureSceneDirector::Present(const FAdventureBeat& Beat, FAdventureState& State, EAdventurePlayback Mode)
{
	const bool bRestore = Mode == EAdventurePlayback::Restore;
	if (State.ShotId.IsNone()) State.ShotId = Definition->DefaultShot;
	auto* Player = SelectShot(State.ShotId);
	if (Player && (bRestore || Beat.Cue != EAdventureCue::None))
	{
		Player->Pause();
		const auto Frame = FFrameTime::FromDecimal(bRestore ? State.Frame : Beat.SequenceFrame);
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(Frame, EUpdatePositionMethod::Jump));
		if (bRestore ? State.bPlaying : Beat.Cue == EAdventureCue::PlayFromFrame) Player->Play();
	}
	for (const auto& Member : Definition->CastMembers) if (Member) Pose(*Member, State, Mode);
	for (const auto& Pair : Objects)
	{
		if (!Pair.Value) continue;
		const bool bObjectHidden = State.World.FindRef(Pair.Key) == 0;
		Pair.Value->SetActorHiddenInGame(bObjectHidden);
		TArray<AActor*> Attachments;
		Pair.Value->GetAttachedActors(Attachments, true, true);
		for (auto* Child : Attachments) Child->SetActorHiddenInGame(bObjectHidden);
	}
	if (Mode == EAdventurePlayback::Play)
		if (auto* Sound = Beat.Sound.LoadSynchronous()) UGameplayStatics::PlaySound2D(this, Sound);
	return Player;
}

void AAdventureSceneDirector::Capture(FAdventureState& State) const
{
	for (const auto& Pair : Characters)
	{
		if (!Pair.Value) continue;
		const auto* Mesh = Pair.Value->FindComponentByClass<USkeletalMeshComponent>();
		if (!Mesh) continue;
		if (Mesh->GetSingleNodeInstance()) State.AnimationTimes.Add(Pair.Key, Mesh->GetPosition());
		else if (const auto* Instance = Mesh->GetAnimInstance())
			State.AnimationTimes.Add(Pair.Key, Instance->Montage_GetPosition(nullptr));
	}
}

void AAdventureSceneDirector::PauseCharacters(bool bPause)
{
	for (const auto& Pair : Characters)
	{
		auto* Mesh = Pair.Value ? Pair.Value->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
		if (!Mesh) continue;
		if (bPause && !Mesh->bPauseAnims)
		{
			Paused.Add(Pair.Key);
			Mesh->bPauseAnims = true;
		}
		else if (!bPause && Paused.Remove(Pair.Key)) Mesh->bPauseAnims = false;
	}
}
