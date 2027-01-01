#include "AdventureDialogueWidget.h"

#include "AdventurePlayerComponent.h"
#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"

#define LOCTEXT_NAMESPACE "AdventureDialogue"

void UAdventureChoiceWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ChoiceButton)
	{
		ChoiceButton->OnClicked.AddUniqueDynamic(this, &UAdventureChoiceWidget::Select);
	}
}

void UAdventureChoiceWidget::Select()
{
	if (Dialogue.IsValid())
	{
		Dialogue->Choose(Index);
	}
}

void UAdventureDialogueWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ContinueButton)
	{
		ContinueButton->OnClicked.AddUniqueDynamic(this, &UAdventureDialogueWidget::ContinueClicked);
	}
	if (HistoryButton && HistoryPanel && HistoryPanel->BackButton && HistoryLimit > 0)
	{
		HistoryButton->OnClicked.AddUniqueDynamic(this, &UAdventureDialogueWidget::ShowHistory);
		HistoryPanel->BackButton->OnClicked.AddUniqueDynamic(this, &UAdventureDialogueWidget::ShowDialogueBody);
	}
	else if (HistoryButton)
	{
		HistoryButton->SetVisibility(ESlateVisibility::Collapsed);
	}
}

bool UAdventureDialogueWidget::Prepare(int32 MaxChoices)
{
	if (!DialogueBody || !LineText || !ContinueButton || !ChoicesPanel ||
		(HistoryPanel && (!HistoryPanel->HistoryText || !HistoryPanel->BackButton)))
	{
		UE_LOG(LogTemp, Warning, TEXT("Adventure: missing required widget bindings in %s."), *GetClass()->GetName());
		return false;
	}
	if (SpeakerText)
	{
		DefaultSpeakerColor = SpeakerText->GetColorAndOpacity();
	}
	BaseSize = LineText->GetFont().Size;
	ChoicesPanel->ClearChildren();
	if (MaxChoices == 0)
	{
		return true;
	}
	if (!ChoiceWidgetClass || ChoiceWidgetClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOG(LogTemp, Warning, TEXT("Adventure: set ChoiceWidgetClass on %s for branching dialogue."), *GetClass()->GetName());
		return false;
	}

	// Prepare all slots before replacing a live session. Later beats only change labels and visibility.
	for (int32 Index = 0; Index < MaxChoices; ++Index)
	{
		UAdventureChoiceWidget* Choice = CreateWidget<UAdventureChoiceWidget>(this, ChoiceWidgetClass);
		if (!Choice || !Choice->ChoiceButton || !Choice->ChoiceText || !ChoicesPanel->AddChild(Choice))
		{
			UE_LOG(LogTemp, Warning, TEXT("Adventure: check choice bindings and ChoicesPanel capacity in %s."), *GetClass()->GetName());
			return false;
		}
		Choice->Index = Index;
		Choice->Dialogue = this;
	}
	return true;
}

void UAdventureDialogueWidget::Present(UAdventurePlayerComponent* Player, const FAdventureBeat& Beat)
{
	Session = Player;
	const FText Name = Beat.SpeakerName();
	if (SpeakerText)
	{
		SpeakerText->SetText(Name);
		SpeakerText->SetColorAndOpacity(Beat.Character ? FSlateColor(Beat.Character->NameColor) : DefaultSpeakerColor);
		SpeakerText->SetVisibility(Name.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	LineText->SetText(Beat.Line);

	const bool bLinear = Beat.Choices.IsEmpty();
	ContinueButton->SetVisibility(bLinear ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	ChoicesPanel->SetVisibility(bLinear ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	for (int32 Index = 0; Index < ChoicesPanel->GetChildrenCount(); ++Index)
	{
		UAdventureChoiceWidget* Choice = CastChecked<UAdventureChoiceWidget>(ChoicesPanel->GetChildAt(Index));
		if (Beat.Choices.IsValidIndex(Index))
		{
			Choice->ChoiceText->SetText(Beat.Choices[Index].Label);
			Choice->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			Choice->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	ShowDialogueBody();
	OnDialogueUpdated(Beat);
}

void UAdventureDialogueWidget::Style(float Scale, float Opacity)
{
	auto Font = LineText->GetFont();
	Font.Size = FMath::RoundToInt(BaseSize * Scale);
	LineText->SetFont(Font);
	if (DialogueBackground)
	{
		FLinearColor Color = DialogueBackground->GetBrushColor();
		Color.A = Opacity;
		DialogueBackground->SetBrushColor(Color);
	}
}

void UAdventureDialogueWidget::Reveal(const FString& Text, bool bComplete)
{
	LineText->SetText(FText::FromString(Text));
	if (ContinueButton->GetVisibility() == ESlateVisibility::Collapsed)
	{
		ChoicesPanel->SetVisibility(bComplete ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
	}
}

void UAdventureDialogueWidget::ShowHistory()
{
	if (!Session.IsValid()) return;
	if (Session->OnHistoryRequested.IsBound())
	{
		Session->OnHistoryRequested.Broadcast();
		return;
	}
	Session->SetReadingPaused(true);
	TArray<FText> History;
	const auto& Log = Session->GetState().History;
	for (int32 I = Log.Num()-1; I >= 0 && History.Num() < HistoryLimit; --I) History.Add(FText::FromString(Log[I]));
	HistoryPanel->HistoryText->SetText(FText::Join(FText::FromString(TEXT("\n\n")), History));
	DialogueBody->SetVisibility(ESlateVisibility::Collapsed);
	HistoryPanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UAdventureDialogueWidget::ShowDialogueBody()
{
	if (Session.IsValid()) Session->SetReadingPaused(false);
	DialogueBody->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (HistoryPanel)
	{
		HistoryPanel->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UAdventureDialogueWidget::ContinueClicked()
{
	Advance();
}

bool UAdventureDialogueWidget::Advance()
{
	return Session.IsValid() && Session->Advance();
}

bool UAdventureDialogueWidget::Choose(int32 ChoiceIndex)
{
	return Session.IsValid() && Session->Choose(ChoiceIndex);
}

#undef LOCTEXT_NAMESPACE
