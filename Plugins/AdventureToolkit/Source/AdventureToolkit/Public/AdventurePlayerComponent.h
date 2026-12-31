#pragma once

#include "AdventureChapter.h"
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

	bool Step(int32 ChoiceIndex);
	void Enter(FName Id);
};
