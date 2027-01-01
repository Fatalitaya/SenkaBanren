#include "AdventureSaveSubsystem.h"
#include "AdventureGameInstance.h"
#include "Components/AudioComponent.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameUserSettings.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequencePlayer.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundBase.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "PipelineStateCache.h"
#include "MovieScene.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace
{
	// Validate the complete byte stream before UE deserializes strings, arrays or class names.
	bool Encode(USaveGame* Object, TArray<uint8>& Data)
	{
		if (!UGameplayStatics::SaveGameToMemory(Object,Data)) return false;
		const uint32 Checksum = FCrc::MemCrc32(Data.GetData(),Data.Num());
		Data.Append(reinterpret_cast<const uint8*>(&Checksum),sizeof(Checksum));
		return true;
	}

	template<class T>
	T* Decode(const FString& Name)
	{
		TArray<uint8> Data;
		if (!UGameplayStatics::LoadDataFromSlot(Data,Name,0) || Data.Num() <= sizeof(uint32)) return nullptr;
		uint32 Checksum;
		FMemory::Memcpy(&Checksum,Data.GetData()+Data.Num()-sizeof(Checksum),sizeof(Checksum));
		Data.SetNum(Data.Num()-sizeof(Checksum),EAllowShrinking::No);
		if (Checksum != FCrc::MemCrc32(Data.GetData(),Data.Num())) return nullptr;
		// The slot determines its type. Loading by the class name embedded in a UE header
		// fails when an earlier build put the class in a now-removed game module.
		FMemoryReader Reader = UGameplayStatics::StripSaveGameHeader(Data);
		if (Reader.IsError()) return nullptr;
		auto* Object = NewObject<T>();
		FObjectAndNameAsStringProxyArchive Archive(Reader,true);
		Object->Serialize(Archive);
		return Archive.IsError() ? nullptr : Object;
	}

	bool SaveProfile(USaveGame* Object,const FString& Name)
	{
		TArray<uint8> Data;
		auto* System = IPlatformFeaturesModule::Get().GetSaveGameSystem();
		return System && Encode(Object,Data) && System->SaveGame(false,*Name,0,Data);
	}

	constexpr int32 RecordVersion = 1;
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
	Chapter = Game->Chapter;
	ProfileName = Game->SlotPrefix + TEXT("_Progress");
	if (UGameplayStatics::DoesSaveGameExist(ProfileName,0)) Progress = Decode<UAdventureProgress>(ProfileName);
	if (!Progress) Progress = NewObject<UAdventureProgress>(this);
	const auto* User = UGameplayStatics::DoesSaveGameExist(Game->PreferencesSlot,0) ? Decode<UAdventurePreferences>(Game->PreferencesSlot) : nullptr;
	bHasPreferences = User && User->Settings.IsValid();
	if (bHasPreferences) Settings = User->Settings;
	const auto* Film = Game->Sequence.Get();
	if (const auto* Scene = Film ? Film->GetMovieScene() : nullptr)
	{
		const auto Range = Scene->GetPlaybackRange();
		FirstFrame = FFrameRate::TransformTime(Range.GetLowerBoundValue(),Scene->GetTickResolution(),Scene->GetDisplayRate()).AsDecimal();
		EndFrame = FFrameRate::TransformTime(Range.GetUpperBoundValue(),Scene->GetTickResolution(),Scene->GetDisplayRate()).AsDecimal();
	}
	Settings.ReadVideo();
	// Compare only the preference that started this process. A later switch may be deferred.
	const TCHAR* Args = FCommandLine::Get();
	bLumenUnavailable = !GIsEditor && Settings.bUseLumenRT && !FAdventureSettings::SupportsLumen() &&
		!FParse::Param(Args,TEXT("dx11")) && !FParse::Param(Args,TEXT("d3d11")) && !FParse::Param(Args,TEXT("nullrhi"));
	Settings.ApplyBlur();
	for (auto Type : Types)
		for (int32 I = 0; I < Count(Type); ++I) ReadSlot(Type,I);
}

bool UAdventureSaveSubsystem::ApplyRendererFallback()
{
	// Wait until BeginPlay. During Initialize the engine still skips scalability changes.
	if (!bLumenUnavailable || !Settings.bUseLumenRT) return false;
	Settings.SetRenderPath(false);
	const bool bSaved = Settings.CommitVideo();
	bRestartPending = bSaved && Settings.NeedsRestart();
	Notice = bSaved ? TEXT("硬件光追不可用，已改用低画质") : TEXT("硬件光追不可用，低画质设置保存失败");
	return bRestartPending;
}

void UAdventureSaveSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(DisplayTimer);
	if (Deadline > 0) Settings.ApplyDisplay();
	if (bMixActive) UGameplayStatics::PopSoundMixModifier(this, Game->VolumeMix);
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

bool UAdventureSaveSubsystem::Compatible(const FAdventureState& State) const
{
	return Chapter && State.Chapter == Chapter->GetChapterId() && Chapter->Beats.Contains(State.Node)
		&& Chapter->InitialVariables.Num() == State.Variables.Num() && Chapter->ValidVariables(State.Variables)
		&& State.bHasSequence == bool(Game->Sequence)
		&& (!State.bHasSequence || (FMath::IsFinite(State.Frame) && State.Frame >= FirstFrame && State.Frame < EndFrame))
		&& FMath::IsFinite(State.PlaySeconds) && State.PlaySeconds >= 0 && State.History.Num() <= 200;
}

void UAdventureSaveSubsystem::ReadSlot(EAdventureRecordType Type, int32 Index)
{
	const FString Name = SlotName(Type,Index);
	FAdventureSlot& Info = Slots.Add(Name);
	Info.Type = Type;
	Info.Index = Index;
	if (!UGameplayStatics::DoesSaveGameExist(Name,0)) return;
	Info.bExists = true;
	const auto* Record = Decode<UAdventureRecord>(Name);
	if (!Record || !Record->Slot.bExists || Record->Slot.Index != Index || Record->Slot.Type != Type)
		Info.Error = TEXT("存档损坏");
	else if (Record->Version != RecordVersion || !Compatible(Record->Slot.State))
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
	Resume = {};
	UGameplayStatics::OpenLevelBySoftObjectPtr(this,Game->StoryMap);
}

bool UAdventureSaveSubsystem::Replay(FName Node)
{
	const auto* State = Progress->Routes.Find(Node);
	if (!State || State->Node != Node || !Compatible(*State) || IsSaving()) return false;
	Resume = *State;
	UGameplayStatics::OpenLevelBySoftObjectPtr(this,Game->StoryMap);
	return true;
}

bool UAdventureSaveSubsystem::LoadSlot(EAdventureRecordType Type, int32 Index)
{
	if (!Find(Type,Index) || IsSaving()) return false;
	ReadSlot(Type,Index);
	const auto* Slot = Find(Type,Index);
	if (!Slot->Valid()) return false;
	Resume = Slot->State;
	UGameplayStatics::OpenLevelBySoftObjectPtr(this,Game->StoryMap);
	return true;
}

bool UAdventureSaveSubsystem::DeleteSlot(EAdventureRecordType Type, int32 Index)
{
	if (!Find(Type,Index) || IsSaving() || !UGameplayStatics::DeleteGameInSlot(SlotName(Type,Index),0)) return false;
	ReadSlot(Type,Index);
	return true;
}

bool UAdventureSaveSubsystem::StartStory(APlayerController* Controller, UAdventurePlayerComponent* Player, ULevelSequencePlayer* Sequence)
{
	if (!Player || !Chapter || (Game->Sequence && !Sequence)) return false;
	Story = Player;
	Story->ReadNodes = Progress->Read;
	Story->OnBeatChanged.AddUniqueDynamic(this,&UAdventureSaveSubsystem::Entered);
	Story->OnLineRead.AddUniqueDynamic(this,&UAdventureSaveSubsystem::ReadLine);
	ApplyReading();
	if (!Resume.Node.IsNone())
	{
		FAdventureState State = MoveTemp(Resume);
		Resume = {};
		return Story->RestoreNode(Controller,Chapter,Sequence,State);
	}
	if (!Story->ShowDialogue(Controller,Chapter,Sequence)) return false;
	if (Game->OpeningSound) UGameplayStatics::PlaySound2D(this,Game->OpeningSound);
	return true;
}

void UAdventureSaveSubsystem::ReadLine()
{
	if (Progress->Read.Contains(Story->CurrentBeat)) return;
	Progress->Read.Add(Story->CurrentBeat);
	if (!SaveProfile(Progress,ProfileName)) Notice = TEXT("已读进度保存失败");
}

void UAdventureSaveSubsystem::Entered(FName Node, const FAdventureBeat& Beat)
{
	Progress->Seen.Add(Node);
	const auto& Path = Story->GetState().Traversed;
	if (!Path.IsEmpty()) Progress->Traversed.AddUnique(Path.Last());
	if (Beat.IsEnding()) Progress->Endings.Add(Node);
	const bool bAutoSave = Node == Chapter->Entry || Beat.bCheckpoint || !Beat.Choices.IsEmpty();
	if (bAutoSave || Beat.IsEnding()) Progress->Routes.Add(Node,Story->ExportState());
	if (!SaveProfile(Progress,ProfileName)) Notice = TEXT("路线进度保存失败");
	if (bAutoSave) SaveSlot(EAdventureRecordType::Auto);
}

bool UAdventureSaveSubsystem::SaveSlot(EAdventureRecordType Type, int32 Index, bool bOverwrite)
{
	if (!IsValid(Story) || Story->CurrentBeat.IsNone() || !Count(Type)) return false;
	if (Type != EAdventureRecordType::Manual)
	{
		int32 Last = Latest(Type);
		for (const auto& Item : Pending) if (Item->Slot.Type == Type) Last = Item->Slot.Index;
		Index = (Last+1) % Count(Type);
	}
	const FAdventureSlot* Existing = Find(Type,Index);
	if (!Existing || (Type == EAdventureRecordType::Manual && (IsSaving() || (Existing->bExists && !bOverwrite)))) return false;
	auto* Record = NewObject<UAdventureRecord>(this);
	Record->Version = RecordVersion;
	auto& Slot = Record->Slot;
	Slot.Type = Type;
	Slot.Index = Index;
	Slot.SavedAt = FDateTime::UtcNow();
	Slot.State = Story->ExportState();
	Slot.Title = Chapter->Title.ToString();
	Slot.Line = Chapter->Beats.FindChecked(Slot.State.Node).Line.ToString();
	Slot.bExists = true;
	Pending.Add(Record);
	// Read the rendered scene before Slate composites the dialogue or save page.
	if (auto* View = GetWorld()->GetGameViewport(); View && View->Viewport && !GUsingNullRHI)
	{
		if (!View->OnDrawn().IsBoundToObject(this)) View->OnDrawn().AddUObject(this,&UAdventureSaveSubsystem::Capture);
	}
	else WriteNext();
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
	WriteNext();
}

void UAdventureSaveSubsystem::WriteNext()
{
	if (bWriting || Pending.IsEmpty()) return;
	if (auto* Client = GetWorld()->GetGameViewport(); Client && Client->OnDrawn().IsBoundToObject(this)) return;
	bWriting = true;
	auto* Record = Pending[0].Get();
	const FString Name = SlotName(Record->Slot.Type,Record->Slot.Index);
	auto* System = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	auto Bytes = MakeShared<TArray<uint8>>();
	if (!System || !Encode(Record,*Bytes))
	{
		Complete(Name,false);
		return;
	}
	System->SaveGameAsync(false,*Name,FPlatformMisc::GetPlatformUserForUserIndex(0),Bytes,
		[Weak = MakeWeakObjectPtr(this)](const FString& Slot, FPlatformUserId, bool bSuccess)
		{
			if (Weak.IsValid()) Weak->Complete(Slot,bSuccess);
		});
}

void UAdventureSaveSubsystem::Complete(const FString& Name, bool bSuccess)
{
	const FAdventureSlot Result = Pending[0]->Slot;
	Pending.RemoveAt(0);
	bWriting = false;
	if (bSuccess) Slots.Add(Name,Result);
	else ReadSlot(Result.Type,Result.Index);
	OnSaved.Broadcast(Result.Type,Result.Index,bSuccess);
	WriteNext();
}
void UAdventureSaveSubsystem::ApplyReading() const
{
	if (IsValid(Story)) Story->ConfigureReading(Settings.Speed,Settings.AutoDelay,Settings.bReadOnly,Settings.Font*.01f,Settings.Opacity*.01f);
}

void UAdventureSaveSubsystem::Mix(const FAdventureSettings& Values, int32 Preview)
{
	auto* Levels = Game->VolumeMix.Get();
	if (!Levels || !GetWorld()) return;
	if (!bMixActive)
	{
		UGameplayStatics::PushSoundMixModifier(this,Levels);
		bMixActive = true;
	}
	for (int32 I=0; I<Values.Volumes.Num(); ++I)
	{
		auto* Channel = Game->SoundClasses.FindRef(EAdventureAudioBus(I)).Get();
		if (!Channel) continue;
		const float Gain = Values.Muted[I] ? 0 : Values.Volumes[I]*.01f;
		UGameplayStatics::SetSoundMixClassOverride(this,Levels,Channel,Gain,1,.04f,I==0);
	}
	if (!Game->PreviewSound || !Values.Volumes.IsValidIndex(Preview)) return;
	auto* Bus = Game->SoundClasses.FindRef(EAdventureAudioBus(Preview)).Get();
	if (!Bus) return;
	if (IsValid(Sample) && Sample->IsPlaying() && Sample->SoundClassOverride == Bus) return;
	StopPreview();
	Sample = UGameplayStatics::CreateSound2D(this,Game->PreviewSound);
	if (Sample)
	{
		Sample->SoundClassOverride = Bus;
		Sample->Play();
	}
}

void UAdventureSaveSubsystem::StopPreview()
{
	if (IsValid(Sample)) Sample->Stop();
	Sample = nullptr;
}

FAdventureSettings UAdventureSaveSubsystem::Defaults() const
{
	FAdventureSettings Result;
	Result.DefaultVideo();
	return Result;
}

bool UAdventureSaveSubsystem::ApplySettings(const FAdventureSettings& Values)
{
	if (Deadline || !Values.IsValid()) return false;
	StopPreview();
	if (Values.Mode == Settings.Mode && Values.Resolution == Settings.Resolution)
	{
		Commit(Values);
		return true;
	}
	Proposed = Values;
	Proposed.ApplyDisplay();
	Deadline = FPlatformTime::Seconds()+15;
	DisplayTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this](float)
	{
		if (SecondsLeft() > 0) return true;
		ConfirmDisplay(false);
		return false;
	}));
	return true;
}

int32 UAdventureSaveSubsystem::SecondsLeft() const
{
	return Deadline > 0 ? FMath::Max(0,FMath::CeilToInt(Deadline-FPlatformTime::Seconds())) : 0;
}

void UAdventureSaveSubsystem::ConfirmDisplay(bool bKeep)
{
	if (!Deadline) return;
	Deadline = 0;
	FTSTicker::GetCoreTicker().RemoveTicker(DisplayTimer);
	if (bKeep) Commit(Proposed);
	else
	{
		Settings.ApplyDisplay();
		Mix(Settings);
		Notice = TEXT("已恢复原显示设置");
	}
}

void UAdventureSaveSubsystem::Commit(const FAdventureSettings& Values)
{
	const bool bChangeRenderer = !bHasPreferences || Settings.bUseLumenRT != Values.bUseLumenRT;
	Settings = Values;
	const bool bSavedVideo = Settings.CommitVideo();
	OnSettingsApplied.Broadcast();
	Mix(Settings);
	ApplyReading();
	auto* Prefs = NewObject<UAdventurePreferences>(this);
	Prefs->Settings = Settings;
	// Allow play even if the profile cannot be written. Setup will retry on the next launch.
	bHasPreferences = true;
	const bool bSaved = SaveProfile(Prefs,Game->PreferencesSlot) && bSavedVideo;
	bRestartPending = bSaved && bChangeRenderer && Settings.NeedsRestart();
	if (!bSaved) Notice = TEXT("设置保存失败");
}
