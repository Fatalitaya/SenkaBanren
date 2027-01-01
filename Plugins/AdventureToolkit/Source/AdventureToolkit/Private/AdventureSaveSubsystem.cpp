#include "AdventureSaveSubsystem.h"
#include "AdventureGameInstance.h"
#include "AdventureSaveCodec.h"
#include "AdventureSettingsSubsystem.h"
#include "AdventureStorySubsystem.h"
#include "Engine/GameViewportClient.h"
#include "ImageUtils.h"
#include "LevelSequencePlayer.h"
#include "Sound/SoundBase.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "PipelineStateCache.h"
#include "MovieScene.h"

namespace
{
	constexpr int32 RecordVersion = 2;
	constexpr EAdventureRecordType Types[] = {EAdventureRecordType::Manual,EAdventureRecordType::Quick,EAdventureRecordType::Auto};
}

bool UAdventureSaveSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Outer->IsA<UAdventureGameInstance>() && Super::ShouldCreateSubsystem(Outer);
}

void UAdventureSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Game = CastChecked<UAdventureGameInstance>(GetGameInstance());
	Journey = Collection.InitializeDependency<UAdventureStorySubsystem>();
	Options = Collection.InitializeDependency<UAdventureSettingsSubsystem>();
	Options->Load(this);
	ProfileName = Game->SlotPrefix + TEXT("_Progress");
	SnapshotName = Game->SlotPrefix + TEXT("_Checkpoints");
	LoadProfiles();
	SelectChapter(Journey->FirstChapter());
	for (auto Type : Types)
		for (int32 I = 0; I < Count(Type); ++I) ReadSlot(Type,I);
}

void UAdventureSaveSubsystem::Deinitialize()
{
	Flush();
	Super::Deinitialize();
}

int32 UAdventureSaveSubsystem::Count(EAdventureRecordType Type)
{
	switch (Type)
	{
	case EAdventureRecordType::Manual: return 60;
	case EAdventureRecordType::Quick: return 3;
	case EAdventureRecordType::Auto: return 10;
	default: return 0;
	}
}

FString UAdventureSaveSubsystem::SlotName(EAdventureRecordType Type, int32 Index) const
{
	return FString::Printf(TEXT("%s_%d_%02d"), *Game->SlotPrefix, int32(Type), Index+1);
}

void UAdventureSaveSubsystem::ReadSlot(EAdventureRecordType Type, int32 Index)
{
	const FString Name = SlotName(Type,Index);
	FAdventureSlot& Info = Slots.Add(Name);
	Info.Type = Type;
	Info.Index = Index;
	if (!UGameplayStatics::DoesSaveGameExist(Name,0)) return;
	Info.bExists = true;
	auto* Record = AdventureSave::Decode<UAdventureRecord>(Name);
	if (!Record || !Record->Slot.bExists || Record->Slot.Index != Index || Record->Slot.Type != Type)
		Info.Error = TEXT("存档损坏");
	else if (!Compatible(Record->Slot.State,Record->Version))
		Info.Error = TEXT("存档版本或章节不兼容");
	else Info = Record->Slot;
}

const FAdventureSlot* UAdventureSaveSubsystem::Find(EAdventureRecordType Type, int32 Index) const
{
	return Slots.Find(SlotName(Type, Index));
}

TArray<FAdventureSlot> UAdventureSaveSubsystem::GetSlots(EAdventureRecordType Type) const
{
	TArray<FAdventureSlot> Result;
	for (int32 I=0; I<Count(Type); ++I) Result.Add(*Find(Type,I));
	return Result;
}

int32 UAdventureSaveSubsystem::Latest(EAdventureRecordType Type) const
{
	const FAdventureSlot* Last = nullptr;
	for (int32 I=0; I<Count(Type); ++I)
	{
		const FAdventureSlot* Slot = Find(Type,I);
		if (Slot->Valid() && (!Last || Last->SavedAt < Slot->SavedAt)) Last = Slot;
	}
	return Last ? Last->Index : INDEX_NONE;
}

FAdventureSlot UAdventureSaveSubsystem::MostRecent() const
{
	FAdventureSlot Result;
	for (auto Type : Types)
	{
		const auto* Slot = Find(Type, Latest(Type));
		if (Slot && Slot->SavedAt > Result.SavedAt) Result = *Slot;
	}
	return Result;
}

bool UAdventureSaveSubsystem::ContinueGame()
{
	if (IsSaving()) return false;
	// A file may have changed since the title screen was opened. LoadSlot refreshes that entry.
	for (FAdventureSlot Last = MostRecent(); Last.Valid(); Last = MostRecent())
	{
		if (LoadSlot(Last.Type,Last.Index)) return true;
	}
	return false;
}

void UAdventureSaveSubsystem::NewGame()
{
	Journey->NewGame();
}

bool UAdventureSaveSubsystem::IsReplaying() const
{
	return Journey->IsReplaying();
}

bool UAdventureSaveSubsystem::Replay(FName Node)
{
	const auto Entries = SnapshotsFor(Chapter->GetChapterId(), Node);
	return !Entries.IsEmpty() && ReplayCheckpoint(Entries[0]);
}

bool UAdventureSaveSubsystem::ReplayCheckpoint(int32 Index)
{
	if (IsSaving() || !Archive->Checkpoints.IsValidIndex(Index)) return false;
	FAdventureState State = Archive->Checkpoints[Index].Snapshot;
	if (!Compatible(State, RecordVersion)) return false;
	State.RunId = FGuid::NewGuid();
	return Journey->Travel(State, true);
}

bool UAdventureSaveSubsystem::LoadSlot(EAdventureRecordType Type, int32 Index)
{
	if (!Find(Type,Index) || IsSaving()) return false;
	ReadSlot(Type,Index);
	auto& Slot = Slots.FindChecked(SlotName(Type,Index));
	if (!Slot.Valid()) return false;
	if (Journey->Travel(Slot.State, false)) return true;
	Slot.Error = TEXT("场景不可用");
	return false;
}

bool UAdventureSaveSubsystem::DeleteSlot(EAdventureRecordType Type, int32 Index)
{
	if (!Find(Type,Index) || IsSaving() || !UGameplayStatics::DeleteGameInSlot(SlotName(Type,Index),0)) return false;
	ReadSlot(Type,Index);
	return true;
}

bool UAdventureSaveSubsystem::StartStory(APlayerController* Controller, UAdventurePlayerComponent* Player, ULevelSequencePlayer* Sequence)
{
	if (!Player || !Chapter) return false;
	Story = Player;
	Story->ReadNodes = Progress->Read;
	Story->OnBeatChanged.AddUniqueDynamic(this,&UAdventureSaveSubsystem::Entered);
	Story->OnLineRead.AddUniqueDynamic(this,&UAdventureSaveSubsystem::ReadLine);
	ApplyReading();
	return Journey->Start(Controller, Player, Sequence, Chapter);
}

void UAdventureSaveSubsystem::ReadLine()
{
	if (Progress->Read.Contains(Story->CurrentBeat)) return;
	Progress->Read.Add(Story->CurrentBeat);
	Progress->Chapters.FindOrAdd(Chapter->GetChapterId()).Read.Add(Story->CurrentBeat);
	ScheduleFlush();
}

void UAdventureSaveSubsystem::Entered(FName Node, const FAdventureBeat& Beat)
{
	auto& View = Progress->Chapters.FindOrAdd(Chapter->GetChapterId());
	View.Seen.Add(Node);
	Progress->Seen.Add(Node);
	const auto& Path = Story->GetState().Traversed;
	if (!Path.IsEmpty())
	{
		View.Traversed.AddUnique(Path.Last());
		Progress->Traversed.AddUnique(Path.Last());
	}
	const bool bResult = Beat.IsEnding() && Beat.Exit != EAdventureExit::SceneExit;
	if (bResult)
	{
		View.Endings.Add(Node);
		Progress->Endings.Add(Node);
	}
	const bool bAutoSave = Node == Chapter->Entry || Beat.bCheckpoint || !Beat.Choices.IsEmpty();
	if (bAutoSave || bResult)
	{
		const auto State = Story->ExportState();
		AddCheckpoint(State);
		Progress->Routes.Add(Node, State);
	}
	ScheduleFlush(bAutoSave || bResult);
	if (bAutoSave && !IsReplaying()) SaveSlot(EAdventureRecordType::Auto);
}

bool UAdventureSaveSubsystem::SaveSlot(EAdventureRecordType Type, int32 Index, bool bOverwrite)
{
	if (!IsValid(Story) || Story->CurrentBeat.IsNone() || !Count(Type)) return false;
	if (IsReplaying() && Type != EAdventureRecordType::Manual) return false;
	if (Type != EAdventureRecordType::Manual)
	{
		int32 Last = Latest(Type);
		for (const auto& Item : Pending) if (Item->Slot.Type == Type) Last = Item->Slot.Index;
		for (int32 Offset = 1; Offset <= Count(Type); ++Offset)
		{
			Index = (Last+Offset) % Count(Type);
			const auto* Candidate = Find(Type, Index);
			if (!Candidate->bExists || Candidate->Valid()) break;
		}
	}
	if (Index < 0 || Index >= Count(Type)) return false;
	if (Type == EAdventureRecordType::Manual) ReadSlot(Type,Index);
	const FAdventureSlot* Existing = Find(Type,Index);
	if (!Existing || (Existing->bExists && (!Existing->Valid() || IsReplaying()))) return false;
	if (Type == EAdventureRecordType::Manual && (IsSaving() || (Existing->bExists && !bOverwrite))) return false;
	auto* Record = NewObject<UAdventureRecord>(this);
	Record->Version = RecordVersion;
	auto& Slot = Record->Slot;
	Slot.Type = Type;
	Slot.Index = Index;
	Slot.SavedAt = FDateTime::UtcNow();
	Slot.State = Story->ExportState();
	if (!Compatible(Slot.State, RecordVersion)) return false;
	Slot.Title = Chapter->Title.ToString();
	Slot.Line = Chapter->Beats.FindChecked(Slot.State.Node).Line.ToString();
	Slot.bExists = true;
	Pending.Add(Record);
	// Read the rendered scene before Slate composites the dialogue or save page.
	if (auto* View = GetWorld()->GetGameViewport(); View && View->Viewport && !GUsingNullRHI)
	{
		if (!View->OnDrawn().IsBoundToObject(this)) View->OnDrawn().AddUObject(this,&UAdventureSaveSubsystem::Capture);
	}
	else WritePending();
	return true;
}

void UAdventureSaveSubsystem::Capture()
{
	auto* Client = GetWorld()->GetGameViewport();
	// DX12 may defer creating the pier's mesh proxies while the initial PSOs compile.
	// Keep the original entry snapshot and wait for the scene before reading back the image.
	if (IsValid(Story) && Story->CurrentBeat == Chapter->Entry && Pending.Num() == 1 &&
		Pending[0]->Slot.Type == EAdventureRecordType::Auto && GetWorld()->GetTimeSeconds() < 2.0 &&
		(GetWorld()->GetTimeSeconds() < .25 || PipelineStateCache::IsPrecaching())) return;
	Client->OnDrawn().RemoveAll(this);
	FViewport* View = Client->Viewport;
	const FIntPoint Size = View->GetSizeXY();
	TArray<FColor> Pixels;
	if (Size.X > 0 && Size.Y > 0 && GetViewportScreenShot(View,Pixels))
	{
		TArray<FColor> Small;
		FImageUtils::ImageResize(Size.X,Size.Y,Pixels,256,144,Small,false);
		TArray<uint8> Bytes;
		FImageUtils::ThumbnailCompressImageArray(256,144,Small,Bytes);
		for (auto& Item : Pending) if (Item->Slot.Thumbnail.IsEmpty()) Item->Slot.Thumbnail = Bytes;
	}
	WritePending();
}

void UAdventureSaveSubsystem::WritePending()
{
	// Travel can drain the same queue without waiting for another viewport draw.
	while (!Pending.IsEmpty())
	{
		auto* Record = Pending[0].Get();
		const auto& Result = Record->Slot;
		const FString Name = SlotName(Result.Type,Result.Index);
		const bool bSuccess = AdventureSave::SaveProfile(Record,Name);
		Pending.RemoveAt(0);
		if (bSuccess)
		{
			Slots.Add(Name,Result);
			if (Result.Type == EAdventureRecordType::Manual) Journey->Promote(Result.State.RunId);
		}
		else ReadSlot(Result.Type,Result.Index);
		OnSaved.Broadcast(Result.Type,Result.Index,bSuccess);
	}
}

void UAdventureSaveSubsystem::Flush()
{
	if (auto* View = Game->GetGameViewportClient()) View->OnDrawn().RemoveAll(this);
	WritePending();
	FTSTicker::GetCoreTicker().RemoveTicker(FlushTimer);
	FlushTimer.Reset();
	FlushProfiles();
}

void UAdventureSaveSubsystem::ApplyReading() const
{
	if (IsValid(Story)) Story->ConfigureReading(Settings.Speed,Settings.AutoDelay,Settings.bReadOnly,Settings.Font*.01f,Settings.Opacity*.01f);
}

// Preserve the original Blueprint and menu entry points.
void UAdventureSaveSubsystem::Mix(const FAdventureSettings& Values, int32 Preview) { Options->Mix(Values, Preview); }
void UAdventureSaveSubsystem::StopPreview() { Options->StopPreview(); }
FAdventureSettings UAdventureSaveSubsystem::Defaults() const { return Options->Defaults(); }
bool UAdventureSaveSubsystem::ApplySettings(const FAdventureSettings& Values) { return Options->ApplySettings(Values); }
void UAdventureSaveSubsystem::ConfirmDisplay(bool bKeep) { Options->ConfirmDisplay(bKeep); }
int32 UAdventureSaveSubsystem::SecondsLeft() const { return Options->SecondsLeft(); }
bool UAdventureSaveSubsystem::HasPreferences() const { return Options->HasPreferences(); }
bool UAdventureSaveSubsystem::IsRestartPending() const { return Options->IsRestartPending(); }
bool UAdventureSaveSubsystem::IsLumenUnavailable() const { return Options->IsLumenUnavailable(); }
bool UAdventureSaveSubsystem::ApplyRendererFallback() { return Options->ApplyRendererFallback(); }
