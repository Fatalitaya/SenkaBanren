#pragma once

#include "AdventureChapter.h"
#include "Blueprint/UserWidget.h"
#include "AdventureDialogueWidget.generated.h"

class UAdventureDialogueWidget;
class UAdventurePlayerComponent;
class UButton;
class UPanelWidget;
class UTextBlock;

/** One reusable choice. The host supplies the label and zero-based index. */
UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureChoiceWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> ChoiceButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> ChoiceText;

private:
	friend class UAdventureDialogueWidget;

	UFUNCTION()
	void Select();

	int32 Index = INDEX_NONE;
	TWeakObjectPtr<UAdventureDialogueWidget> Dialogue;
};

/** Place HistoryText inside a scroll box in the project's Widget Blueprint. */
UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureHistoryWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	friend class UAdventureDialogueWidget;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> HistoryText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> BackButton;
};

/** Bind a project-defined UMG layout by name. No native layout or viewport policy. */
UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureDialogueWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Required only for chapters containing choices. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Dialogue")
	TSubclassOf<UAdventureChoiceWidget> ChoiceWidgetClass;

	/** Zero disables history. Entries are scoped to a single presentation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Dialogue", meta=(ClampMin="0", ClampMax="500"))
	int32 HistoryLimit = 200;

	UFUNCTION(BlueprintCallable, Category="Dialogue")
	bool Advance();

	UFUNCTION(BlueprintCallable, Category="Dialogue")
	bool Choose(int32 ChoiceIndex);

protected:
	virtual void NativeOnInitialized() override;

	/** Runs after the bound controls have been updated. */
	UFUNCTION(BlueprintImplementableEvent, Category="Dialogue")
	void OnDialogueUpdated(const FAdventureBeat& Beat);

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UWidget> DialogueBody;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> SpeakerText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> LineText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> ContinueButton;

	/** An empty multi-child container reserved for dynamically created choices. */
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> ChoicesPanel;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> HistoryButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UAdventureHistoryWidget> HistoryPanel;

private:
	friend class UAdventurePlayerComponent;

	bool Prepare(int32 MaxChoices);
	void Reveal(const FString& Text, bool bComplete);
	void Style(float Scale, float Opacity);
	int32 BaseSize = 0;
	void Present(UAdventurePlayerComponent* Player, const FAdventureBeat& Beat);

	UFUNCTION()
	void ContinueClicked();

	UFUNCTION()
	void ShowHistory();

	UFUNCTION()
	void ShowDialogueBody();

	TWeakObjectPtr<UAdventurePlayerComponent> Session;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<class UBorder> DialogueBackground;
	FSlateColor DefaultSpeakerColor;
};
