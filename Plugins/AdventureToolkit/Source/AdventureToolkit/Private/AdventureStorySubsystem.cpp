#include "AdventureStorySubsystem.h"
#include "AdventureGameInstance.h"
#include "AdventureSaveSubsystem.h"
#include "AdventureSceneDirector.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Sound/SoundBase.h"

bool UAdventureStorySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Outer->IsA<UAdventureGameInstance>() && Super::ShouldCreateSubsystem(Outer);
}

void UAdventureStorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Game = CastChecked<UAdventureGameInstance>(GetGameInstance());
}

UAdventureChapter* UAdventureStorySubsystem::FirstChapter() const
{
	if (Game->Campaign && !Game->Campaign->Chapters.IsEmpty())
		return Game->Campaign->Chapters[0].Chapter.LoadSynchronous();
	return Game->Chapter;
}

UAdventureChapter* UAdventureStorySubsystem::LoadingChapter() const
{
	return Pending.Chapter.IsNone() ? FirstChapter() : Book(Pending.Chapter);
}

UAdventureChapter* UAdventureStorySubsystem::Book(FName Id) const
{
	if (!Game->Campaign) return Game->Chapter && Game->Chapter->GetChapterId() == Id ? Game->Chapter.Get() : nullptr;
	const auto* Item = Game->Campaign->Find(Id);
	auto* Result = Item ? Item->Chapter.LoadSynchronous() : nullptr;
	return Result && Result->GetChapterId() == Id ? Result : nullptr;
}

UAdventureSceneDefinition* UAdventureStorySubsystem::Scene(FName Chapter, FName Id) const
{
	const auto* Item = Game->Campaign ? Game->Campaign->Find(Chapter) : nullptr;
	return Item ? Item->Scene(Id) : nullptr;
}

void UAdventureStorySubsystem::Register(AAdventureSceneDirector* Director)
{
	Registered = Director;
}

void UAdventureStorySubsystem::RegisterLegacy(UAdventurePlayerComponent* Player)
{
	if (!Game->Campaign) Legacy = Player;
}

void UAdventureStorySubsystem::NewGame()
{
	const auto* First = FirstChapter();
	if (!First) return;
	FAdventureState State;
	if (Game->Campaign) State.Variables = Game->Campaign->Variables;
	const auto* Opening = Scene(First->GetChapterId(), NAME_None);
	FAdventureStorySession::Begin(State, *First, Opening ? Opening->SceneId : NAME_None);
	Travel(State, false);
}

bool UAdventureStorySubsystem::Travel(const FAdventureState& State, bool bTemporary)
{
	const auto* Target = Scene(State.Chapter, State.Scene);
	if (Game->Campaign && !Target) return false;
	const auto Map = Target ? Target->Map : Game->StoryMap;
	if (Map.IsNull()) return false;
	Game->GetSubsystem<UAdventureSaveSubsystem>()->Flush();
	Pending = State;
	CurrentId = State.RunId;
	bReplay = bTemporary;
	UGameplayStatics::OpenLevelBySoftObjectPtr(this, Map);
	return true;
}

UAdventurePlayerComponent* UAdventureStorySubsystem::Bind(APlayerController* Controller)
{
	auto* Library = Game->GetSubsystem<UAdventureSaveSubsystem>();
	const FString Map = UGameplayStatics::GetCurrentLevelName(Controller, true);
	AAdventureSceneDirector* Director = Registered.Get();
	UAdventurePlayerComponent* Player = Legacy.Get();
	auto* Chapter = Game->Campaign ? nullptr : FirstChapter();
	ULevelSequencePlayer* Sequence = nullptr;
	if (Game->Campaign)
	{
		if (!Director || Director->GetWorld() != Controller->GetWorld() || !Director->DialogueOwner) return nullptr;
		const auto* Definition = Director->Definition.Get();
		if (Definition->Map.ToSoftObjectPath().GetAssetName() != Map) return nullptr;
		if (!Pending.Chapter.IsNone())
		{
			if (Scene(Pending.Chapter, Pending.Scene) != Definition) return nullptr;
			Chapter = Book(Pending.Chapter);
		}
		else
		{
			const auto* Entry = Game->Campaign->Chapters.FindByPredicate([&](const auto& Item)
			{
				return Item.Scenes.Contains(Definition);
			});
			Chapter = Entry ? Entry->Chapter.LoadSynchronous() : nullptr;
		}
		if (!Chapter) return nullptr;
		Player = Director->DialogueOwner->FindComponentByClass<UAdventurePlayerComponent>();
		if (!Player) return nullptr;
		Player->Director = Director;
		Sequence = Director->SelectShot(Pending.ShotId);
		if (!Sequence && !Definition->DefaultShot.IsNone()) return nullptr;
		if (!Pending.RunId.IsValid())
		{
			Pending.Variables = Game->Campaign->Variables;
			FAdventureStorySession::Begin(Pending, *Chapter, Definition->SceneId);
		}
		for (const auto& Member : Definition->CastMembers)
		{
			if (!Member) continue;
			auto& Status = Pending.Characters.FindOrAdd(Member->CharacterId);
			Status.CharacterId = Member->CharacterId;
		}
	}
	else if (Game->Sequence)
	{
		ALevelSequenceActor* Actor = nullptr;
		FMovieSceneSequencePlaybackSettings Playback;
		Playback.bPauseAtEnd = true;
		Sequence = ULevelSequencePlayer::CreateLevelSequencePlayer(this, Game->Sequence, Playback, Actor);
		if (!Sequence) return nullptr;
	}
	Library->SelectChapter(Chapter);
	return Library->StartStory(Controller, Player, Sequence) ? Player : nullptr;
}

bool UAdventureStorySubsystem::Start(APlayerController* Controller, UAdventurePlayerComponent* Player,
	ULevelSequencePlayer* Sequence, UAdventureChapter* Chapter)
{
	auto State = MoveTemp(Pending);
	Pending = {};
	if (!State.RunId.IsValid()) FAdventureStorySession::Begin(State, *Chapter);
	CurrentId = State.RunId;
	const bool bRestore = !State.Node.IsNone();
	const auto* Definition = Scene(State.Chapter, State.Scene);
	const FName Entry = bRestore ? State.Node : Definition ? Definition->Entry : Chapter->Entry;
	if (!Player->OpenRun(Controller, Chapter, Sequence, Entry, State)) return false;
	if (!bRestore && Game->OpeningSound && State.History.IsEmpty() && Chapter == FirstChapter())
		UGameplayStatics::PlaySound2D(this, Game->OpeningSound);
	return true;
}

void UAdventureStorySubsystem::Finish(const FAdventureState& State)
{
	Game->GetSubsystem<UAdventureSaveSubsystem>()->Flush();
	const auto* Chapter = Book(State.Chapter);
	const auto* Last = Chapter ? Chapter->Beats.Find(State.Node) : nullptr;
	if (Game->Campaign && Last && (Last->Exit == EAdventureExit::ChapterResult || Last->Exit == EAdventureExit::SceneExit))
	{
		const bool bScene = Last->Exit == EAdventureExit::SceneExit;
		const auto& Entries = Game->Campaign->Chapters;
		const int32 Index = bScene ? Game->Campaign->IndexOf(State.Chapter) :
			Last->Destination.IsNone() ? Game->Campaign->IndexOf(State.Chapter) + 1 : Game->Campaign->IndexOf(Last->Destination);
		if (Entries.IsValidIndex(Index))
		{
			const auto* Target = Entries[Index].Scene(bScene ? Last->Destination : NAME_None);
			const auto* Next = Entries[Index].Chapter.LoadSynchronous();
			if (Target && Next)
			{
				FAdventureState Carry = State;
				FAdventureStorySession::Begin(Carry, *Next, Target->SceneId);
				if (Travel(Carry, bReplay)) return;
			}
		}
		Game->GetSubsystem<UAdventureSaveSubsystem>()->Notice = TEXT("无法进入下一场景");
	}
	Title();
}

void UAdventureStorySubsystem::Promote(FGuid Id)
{
	if (CurrentId == Id) bReplay = false;
}

void UAdventureStorySubsystem::Title()
{
	auto* Library = Game->GetSubsystem<UAdventureSaveSubsystem>();
	Library->Flush();
	bReplay = false;
	CurrentId.Invalidate();
	Pending = {};
	UGameplayStatics::OpenLevelBySoftObjectPtr(this, Game->TitleMap);
}
