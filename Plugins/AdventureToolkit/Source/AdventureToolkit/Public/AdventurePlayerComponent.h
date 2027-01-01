#pragma once

#include "AdventureStorySession.h"
#include "Components/ActorComponent.h"
#include "AdventurePlayerComponent.generated.h"

class UAdventureDialogueWidget;
class ULevelSequencePlayer;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAdventureBeatEvent, FName, BeatId, const FAdventureBeat&, Beat);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAdventureEndEvent);

/** Call ShowDialogue from a sequence event or its OnFinished handler. */
UCLASS(ClassGroup=(Adventure), meta=(BlueprintSpawnableComponent))
class ADVENTURETOOLKIT_API UAdventurePlayerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure")
	TSubclassOf<UAdventureDialogueWidget> DialogueClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure")
	int32 DialogueZOrder = 0;

	/** If enabled, show the cursor and restore its previous state on close. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure")
	bool bShowMouseCursorDuringDialogue = false;

	/** Show the configured dialogue widget. An empty StartAt uses Entry. */
	UFUNCTION(BlueprintCallable, Category="Adventure", meta=(AdvancedDisplay="StartAt"))
	bool ShowDialogue(APlayerController* Controller, UAdventureChapter* Chapter, ULevelSequencePlayer* SequencePlayer, FName StartAt = NAME_None);

	/** Display one standalone line, optionally seeking the supplied level sequence. */
	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool ShowLine(APlayerController* Controller, const FAdventureBeat& Line, ULevelSequencePlayer* SequencePlayer);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	void CloseDialogue();

	UPROPERTY(BlueprintAssignable, Category="Adventure")
	FAdventureBeatEvent OnBeatChanged;

	UPROPERTY(BlueprintAssignable, Category="Adventure")
	FAdventureEndEvent OnFinished;

	UPROPERTY(BlueprintReadOnly, Transient, Category="Adventure")
	FName CurrentBeat;

	/** Data-only playback for editor previews and custom presenters. Skips camera cues. */
	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool StartChapter(UAdventureChapter* Chapter);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool Advance();

	/** Choice indices are zero-based. */
	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool Choose(int32 ChoiceIndex);

	UFUNCTION(BlueprintPure, Category="Adventure")
	bool GetCurrentBeat(FAdventureBeat& OutBeat) const;

	UFUNCTION(BlueprintPure, Category="Adventure")
	FAdventureState ExportState() const;

	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool RestoreNode(APlayerController* Controller, UAdventureChapter* Chapter, ULevelSequencePlayer* SequencePlayer, const FAdventureState& State);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	void SetReadingPaused(bool bPause);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	void SetAutoRead(bool bEnable);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	void SetFastForward(bool bEnable);

	UFUNCTION(BlueprintCallable, Category="Adventure")
	void ConfigureReading(float CharactersPerSecond, float Delay, bool bOnlyRead, float FontScale, float Opacity);

	UPROPERTY(BlueprintReadOnly, Category="Adventure") bool bAutoRead = false;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") bool bFastForward = false;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") bool bReadingPaused = false;
	UPROPERTY(BlueprintReadOnly, Category="Adventure") bool bLineComplete = false;
	UPROPERTY(BlueprintAssignable, Category="Adventure") FAdventureEndEvent OnLineRead;
	UPROPERTY(BlueprintAssignable, Category="Adventure") FAdventureEndEvent OnHistoryRequested;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure", meta=(ClampMin="0", ClampMax="500")) int32 HistoryLimit = 200;

	/** Seed with the chapter's global read set before opening a session. */
	UPROPERTY(BlueprintReadWrite, Category="Adventure") TSet<FName> ReadNodes;
	const FAdventureState& GetState() const { return Progress; }
	UAdventureDialogueWidget* GetPanel() const { return Panel; }
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	UAdventurePlayerComponent();

	virtual void InitializeComponent() override;
	TWeakObjectPtr<class AAdventureSceneDirector> Director;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UAdventureDialogueWidget> Panel;

	UPROPERTY(Transient)
	TObjectPtr<ULevelSequencePlayer> Player;

	bool bPreviousCursor = false;
	bool bRestoreCursor = false;

	UPROPERTY(Transient)
	TObjectPtr<UAdventureChapter> ActiveChapter;

public:
	// A carried run has no current node. A restore already contains entry effects.
	bool OpenRun(APlayerController* Controller, UAdventureChapter* Chapter, ULevelSequencePlayer* Sequence,
		FName Entry, const FAdventureState& Run);
	const FAdventureState& GetCompletedState() const { return Completed; }

private:
	FAdventureState Completed;
	bool Step(int32 ChoiceIndex);
	bool Open(APlayerController* Controller, UAdventureChapter* Chapter, ULevelSequencePlayer* SequencePlayer, FName Entry, const FAdventureState* Restore);
	void Enter(FName Id, const FAdventureState* Restore = nullptr);
	void Reveal(int32 Count, bool bNotify = true);
	UPROPERTY(Transient) FAdventureState Progress;
	FString FullLine;
	float Speed = 0;
	float AutoDelay = 2;
	float FontFactor = 1;
	float Alpha = .85f;
	float Elapsed = 0;
	bool bReadOnly = true;
	bool bPreviouslyRead = false;
	bool bResumeSequence = false;
};
