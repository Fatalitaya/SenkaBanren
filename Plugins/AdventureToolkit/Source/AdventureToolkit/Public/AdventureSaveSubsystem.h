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

UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureProgress : public USaveGame
{
	GENERATED_BODY()
public:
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
	bool HasPreferences() const { return bHasPreferences; }
	bool IsRestartPending() const { return bRestartPending; }
	bool IsLumenUnavailable() const { return bLumenUnavailable; }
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

private:
	UPROPERTY() TMap<FString,FAdventureSlot> Slots;
	UPROPERTY() TArray<TObjectPtr<UAdventureRecord>> Pending;
	UPROPERTY() TObjectPtr<UAdventurePlayerComponent> Story;
	double FirstFrame = 0;
	double EndFrame = 0;
	UPROPERTY() FAdventureState Resume;
	FString ProfileName;
	UPROPERTY() TObjectPtr<class UAudioComponent> Sample;
	FAdventureSettings Proposed;
	double Deadline = 0;
	bool bHasPreferences = false;
	bool bRestartPending = false;
	bool bLumenUnavailable = false;
	bool bMixActive = false;
	bool bWriting = false;
	UFUNCTION() void Entered(FName Node, const FAdventureBeat& Beat);
	UFUNCTION() void ReadLine();
	bool Compatible(const FAdventureState& State) const;
	void ReadSlot(EAdventureRecordType Type,int32 Index);
	void Capture();
	void WriteNext();
	void Complete(const FString& Name,bool bSuccess);
	void Commit(const FAdventureSettings& Values);
	FTSTicker::FDelegateHandle DisplayTimer;
};
