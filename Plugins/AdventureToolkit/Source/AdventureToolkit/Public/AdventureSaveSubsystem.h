#pragma once

#include "AdventurePlayerComponent.h"
#include "AdventureSettings.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AdventureSaveSubsystem.generated.h"

UENUM(BlueprintType)
enum class EAdventureRecordType : uint8 { Manual, Quick, Auto };

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureSlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Adventure") EAdventureRecordType Type = EAdventureRecordType::Manual;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") int32 Index = 0;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FDateTime SavedAt;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FString Title;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FString Line;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TArray<uint8> Thumbnail;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FAdventureState State;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") bool bExists = false;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FString Error;
	bool Valid() const { return bExists && Error.IsEmpty(); }
};

UCLASS()
class ADVENTURETOOLKIT_API UAdventureRecord : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 0;
	UPROPERTY() FAdventureSlot Slot;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureChapterProgress
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TSet<FName> Read;
	UPROPERTY(BlueprintReadOnly) TSet<FName> Seen;
	UPROPERTY(BlueprintReadOnly) TArray<FAdventureRouteStep> Traversed;
	UPROPERTY(BlueprintReadOnly) TSet<FName> Endings;
};

UCLASS()
class ADVENTURETOOLKIT_API UAdventureSnapshots : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 2;
	UPROPERTY() TArray<FAdventureCheckpoint> Checkpoints;
};

UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureProgress : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY(BlueprintReadOnly) TMap<FName,FAdventureChapterProgress> Chapters;
	// Version 1 fields double as the active chapter view for existing Blueprints.
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TSet<FName> Read;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TSet<FName> Seen;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TArray<FAdventureRouteStep> Traversed;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TSet<FName> Endings;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TMap<FName, FAdventureState> Routes;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FAdventureSaveEvent, EAdventureRecordType, Type, int32, Index, bool, bSuccess);

UCLASS()
class ADVENTURETOOLKIT_API UAdventureSaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UPROPERTY(BlueprintReadOnly, Category="Adventure") TObjectPtr<UAdventureChapter> Chapter;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TObjectPtr<UAdventureProgress> Progress;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") FAdventureSettings Settings;
	UPROPERTY(BlueprintAssignable, Category="Adventure") FAdventureSaveEvent OnSaved;
	UPROPERTY(BlueprintAssignable, Category="Adventure") FAdventureEndEvent OnSettingsApplied;

	UFUNCTION(BlueprintCallable, Category="Adventure") void NewGame();
	UFUNCTION(BlueprintCallable, Category="Adventure") bool ContinueGame();
	UFUNCTION(BlueprintCallable, Category="Adventure") bool LoadSlot(EAdventureRecordType Type, int32 Index);
	UFUNCTION(BlueprintCallable, Category="Adventure") bool Replay(FName Node);
	UFUNCTION(BlueprintCallable, Category="Adventure") TArray<FAdventureSlot> GetSlots(EAdventureRecordType Type) const;
	UFUNCTION(BlueprintCallable, Category="Adventure") bool SaveSlot(EAdventureRecordType Type, int32 Index = 0, bool bOverwrite = false);
	UFUNCTION(BlueprintCallable, Category="Adventure") bool DeleteSlot(EAdventureRecordType Type, int32 Index);
	UFUNCTION(BlueprintPure, Category="Adventure") bool IsSaving() const { return !Pending.IsEmpty(); }
	UFUNCTION(BlueprintPure, Category="Adventure") int32 Latest(EAdventureRecordType Type) const;
	UFUNCTION(BlueprintPure, Category="Adventure") FAdventureSettings Defaults() const;
	UFUNCTION(BlueprintCallable, Category="Adventure") bool ApplySettings(const FAdventureSettings& Values);
	UFUNCTION(BlueprintCallable, Category="Adventure") void ConfirmDisplay(bool bKeep);
	UFUNCTION(BlueprintPure, Category="Adventure") int32 SecondsLeft() const;
	bool HasPreferences() const;
	bool IsRestartPending() const;
	bool IsLumenUnavailable() const;
	bool ApplyRendererFallback();

	static int32 Count(EAdventureRecordType Type);
	FString SlotName(EAdventureRecordType Type, int32 Index) const;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") TObjectPtr<class UAdventureGameInstance> Game;
	const FAdventureSlot* Find(EAdventureRecordType Type,int32 Index) const;
	FAdventureSlot MostRecent() const;
	bool StartStory(APlayerController* Controller, UAdventurePlayerComponent* Player, ULevelSequencePlayer* Sequence);
	void ApplyReading() const;
	void Mix(const FAdventureSettings& Values, int32 Preview = INDEX_NONE);
	void StopPreview();
	FString Notice;
	UPROPERTY() TObjectPtr<class UAdventureStorySubsystem> Journey;
	UPROPERTY() TObjectPtr<class UAdventureSettingsSubsystem> Options;
	UPROPERTY() TObjectPtr<UAdventureSnapshots> Archive;
	void SelectChapter(UAdventureChapter* Book);
	void Flush();
	bool Compatible(FAdventureState& State, int32 Version) const;
	TArray<int32> SnapshotsFor(FName ChapterId, FName Node) const;
	UFUNCTION(BlueprintCallable, Category="Adventure") bool ReplayCheckpoint(int32 Index);
	UFUNCTION(BlueprintPure, Category="Adventure") bool IsReplaying() const;
	void PopulateView(UAdventureProgress& View, FName ChapterId) const;

private:
	UPROPERTY() TMap<FString,FAdventureSlot> Slots;
	UPROPERTY() TArray<TObjectPtr<UAdventureRecord>> Pending;
	UPROPERTY() TObjectPtr<UAdventurePlayerComponent> Story;
	FString ProfileName;
	FString SnapshotName;
	bool bDirtyProgress = false;
	bool bDirtySnapshots = false;
	FTSTicker::FDelegateHandle FlushTimer;
	void ScheduleFlush(bool bSnapshots = false);
	void FlushProfiles();
	void LoadProfiles();
	void AddCheckpoint(const FAdventureState& State);
	UFUNCTION() void Entered(FName Node, const FAdventureBeat& Beat);
	UFUNCTION() void ReadLine();
	void ReadSlot(EAdventureRecordType Type,int32 Index);
	void Capture();
	void WritePending();
};
