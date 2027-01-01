#pragma once

#include "AdventureChapter.h"
#include "Blueprint/UserWidget.h"
#include "AdventureDialogueWidget.generated.h"

class UAdventureDialogueWidget;
class UAdventurePlayerComponent;
class UButton;
class UPanelWidget;
class UScrollBox;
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
	int32 BaseSize = 0;
	FText Caption;
	TWeakObjectPtr<UAdventureDialogueWidget> Dialogue;
};

/** The history blueprint supplies its own transcript and back button. */
UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureHistoryWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	friend class UAdventureDialogueWidget;
	void BuildLayout();
	int32 BaseSize = 0;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> Transcript;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> HistoryText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> BackButton;
};

/** Set the player component's DialogueClass to a Widget Blueprint derived from this template. */
UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureDialogueWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Arrange the bound controls in the native template when DialogueBody and ChoicesPanel are vertical boxes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Dialogue")
	bool bUseTemplateLayout = true;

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

	UFUNCTION(BlueprintCallable, Category="Dialogue")
	void NavigateChoice(int32 Direction);

	/** Confirm the highlighted choice, or advance the current line. */
	UFUNCTION(BlueprintCallable, Category="Dialogue")
	bool AcceptChoice();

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

	void BuildLayout();
	void UpdateChoices();
	bool Prepare(int32 MaxChoices);
	void Reveal(const FString& Text, bool bComplete);
	void Style(float Scale, float Opacity);
	int32 BaseSize = 0;
	int32 ChoiceCount = 0;
	int32 Highlighted = INDEX_NONE;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> TextScroll;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> ChoiceScroll;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NavigationHint;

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
