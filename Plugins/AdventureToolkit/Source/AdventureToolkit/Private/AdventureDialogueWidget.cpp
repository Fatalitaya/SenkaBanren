#include "AdventureDialogueWidget.h"

#include "AdventureGameMode.h"
#include "AdventurePlayerComponent.h"
#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"

#define LOCTEXT_NAMESPACE "AdventureDialogue"

void UAdventureChoiceWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ChoiceButton) ChoiceButton->OnClicked.AddUniqueDynamic(this, &UAdventureChoiceWidget::Select);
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
	BuildLayout();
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
		if (ChoiceScroll)
		{
			Choice->BaseSize = Choice->ChoiceText->GetFont().Size;
			Choice->ChoiceText->SetAutoWrapText(true);
			Choice->ChoiceText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
			CastChecked<UVerticalBoxSlot>(Choice->Slot)->SetPadding(FMargin(0, 8, 0, 0));
		}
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

	ChoiceCount = Beat.Choices.Num();
	const bool bLinear = ChoiceCount == 0;
	Highlighted = bLinear || !ChoiceScroll ? INDEX_NONE : 0;
	if (TextScroll) TextScroll->ScrollToStart();
	if (ChoiceScroll)
	{
		ChoiceScroll->ScrollWidgetIntoView(nullptr);
		ChoiceScroll->ScrollToStart();
	}
	ContinueButton->SetVisibility(bLinear ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	ChoicesPanel->SetVisibility(bLinear ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	for (int32 Index = 0; Index < ChoicesPanel->GetChildrenCount(); ++Index)
	{
		UAdventureChoiceWidget* Choice = CastChecked<UAdventureChoiceWidget>(ChoicesPanel->GetChildAt(Index));
		if (Beat.Choices.IsValidIndex(Index))
		{
			Choice->Caption = Beat.Choices[Index].Label;
			Choice->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			Choice->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	UpdateChoices();
	ShowDialogueBody();
	OnDialogueUpdated(Beat);
}

void UAdventureDialogueWidget::UpdateChoices()
{
	const auto* Owner = GetOwningPlayer<AAdventurePlayerController>();
	const auto* Library = Owner ? UGameInstance::GetSubsystem<UAdventureSaveSubsystem>(Owner->GetGameInstance()) : nullptr;
	const auto* Keys = Library && Library->Settings.Keys.Num() == int32(EAdventureKey::Count) ? &Library->Settings.Keys : nullptr;
	if (NavigationHint && Keys && ChoiceCount)
	{
		const auto& Up = (*Keys)[int32(EAdventureKey::Up)];
		const auto& Down = (*Keys)[int32(EAdventureKey::Down)];
		NavigationHint->SetText(FText::Format(LOCTEXT("ChoiceHint", "{0} / {1} 选择    {2} 确认"),
			Up == EKeys::Up ? FText::FromString(TEXT("↑")) : Up.GetDisplayName(true),
			Down == EKeys::Down ? FText::FromString(TEXT("↓")) : Down.GetDisplayName(true),
			(*Keys)[int32(EAdventureKey::Accept)].GetDisplayName(false)));
	}
	for (int32 Index = 0; Index < ChoiceCount; ++Index)
	{
		auto* Choice = CastChecked<UAdventureChoiceWidget>(ChoicesPanel->GetChildAt(Index));
		FText Label = Choice->Caption;
		const int32 KeyIndex = int32(EAdventureKey::One) + Index;
		if (ChoiceScroll && Keys && Keys->IsValidIndex(KeyIndex))
		{
			Label = FText::Format(LOCTEXT("ChoiceKey", "[{0}]    {1}"), (*Keys)[KeyIndex].GetDisplayName(false), Label);
		}
		if (Highlighted != INDEX_NONE)
		{
			Label = FText::Format(Highlighted == Index ? LOCTEXT("Selected", "▶  {0}") : LOCTEXT("Unselected", "    {0}"), Label);
		}
		Choice->ChoiceText->SetText(Label);
	}
}

void UAdventureDialogueWidget::NavigateChoice(int32 Direction)
{
	if (!Session.IsValid() || Session->bReadingPaused || !Session->bLineComplete || !ChoiceCount || !Direction) return;
	if (Highlighted == INDEX_NONE) Highlighted = Direction > 0 ? 0 : ChoiceCount - 1;
	else Highlighted = (Highlighted + ChoiceCount + FMath::Sign(Direction)) % ChoiceCount;
	UpdateChoices();
	if (ChoiceScroll) ChoiceScroll->ScrollWidgetIntoView(ChoicesPanel->GetChildAt(Highlighted), false);
}

bool UAdventureDialogueWidget::AcceptChoice()
{
	if (!Session.IsValid() || !Session->bLineComplete || !ChoiceCount) return Advance();
	if (Highlighted == INDEX_NONE)
	{
		NavigateChoice(1);
		return false;
	}
	return Choose(Highlighted);
}

void UAdventureDialogueWidget::Style(float Scale, float Opacity)
{
	auto ScaleText = [Scale](UTextBlock* Label, int32 Size)
	{
		auto Font = Label->GetFont();
		Font.Size = FMath::RoundToInt(Size * Scale);
		Label->SetFont(Font);
	};
	ScaleText(LineText, BaseSize);
	if (ChoiceScroll)
	{
		for (int32 Index = 0; Index < ChoicesPanel->GetChildrenCount(); ++Index)
		{
			auto* Choice = CastChecked<UAdventureChoiceWidget>(ChoicesPanel->GetChildAt(Index));
			ScaleText(Choice->ChoiceText, Choice->BaseSize);
		}
		if (HistoryPanel && HistoryPanel->BaseSize) ScaleText(HistoryPanel->HistoryText, HistoryPanel->BaseSize);
		// Applying settings can also change the shortcuts while a choice is visible.
		UpdateChoices();
	}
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
	if (TextScroll && !bComplete) TextScroll->ScrollToEnd();
	if (NavigationHint)
	{
		NavigationHint->SetVisibility(ChoiceCount && bComplete ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		ContinueButton->SetVisibility(ChoiceCount && bComplete ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
	if (ChoiceCount)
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
	HistoryPanel->HistoryText->SetText(History.IsEmpty() ? LOCTEXT("Empty", "暂无历史记录") : FText::Join(FText::FromString(TEXT("\n\n")), History));
	if (HistoryPanel->Transcript) HistoryPanel->Transcript->ScrollToStart();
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
