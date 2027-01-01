#include "AdventureDialogueWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

#define LOCTEXT_NAMESPACE "AdventureDialogue"

namespace
{
	UTextBlock* ReadingLabel(UWidgetTree* Tree, FName Name, int32 Size, const FText& Text = FText::GetEmpty())
	{
		auto* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		auto Font = Label->GetFont();
		Font.TypefaceFontName = TEXT("Regular");
		Font.Size = Size;
		Label->SetFont(Font);
		Label->SetText(Text);
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		Label->SetVisibility(ESlateVisibility::HitTestInvisible);
		return Label;
	}

	void WrapReadingText(UTextBlock* Label)
	{
		Label->SetAutoWrapText(true);
		Label->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		Label->SetLineHeightPercentage(1.12f);
		Label->SetApplyLineHeightToBottomLine(false);
	}

	// Center-aligning the requested reading width lets Slate clamp it to narrow viewports.
	UOverlay* ReadingColumn(UWidgetTree* Tree, UWidget* Content, EVerticalAlignment Alignment)
	{
		auto* Root = Tree->ConstructWidget<UOverlay>();
		Tree->RootWidget = Root;
		auto* Column = Tree->ConstructWidget<USizeBox>();
		Column->SetWidthOverride(1280.f);
		Column->SetContent(Content);
		auto* Placement = Root->AddChildToOverlay(Column);
		Placement->SetHorizontalAlignment(HAlign_Center);
		Placement->SetVerticalAlignment(Alignment);
		Placement->SetPadding(FMargin(40, 74, 40, 32));
		return Root;
	}

	UScrollBox* ReadingScroll(UWidgetTree* Tree, UVerticalBox* Body, UWidget* Child, float MaxHeight, ESlateSizeRule::Type SizeRule)
	{
		auto* Limit = Tree->ConstructWidget<USizeBox>();
		Limit->SetMaxDesiredHeight(MaxHeight);
		Body->AddChildToVerticalBox(Limit)->SetSize(SizeRule);
		auto* Scroll = Tree->ConstructWidget<UScrollBox>();
		Scroll->SetAllowOverscroll(false);
		Scroll->SetAllowRightClickDragScrolling(false);
		Scroll->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
		Limit->SetContent(Scroll);
		Scroll->AddChild(Child);
		return Scroll;
	}
}

void UAdventureHistoryWidget::BuildLayout()
{
	auto* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(.012f, .02f, .04f, .96f));
	Background->SetPadding(FMargin(36, 24));
	ReadingColumn(WidgetTree, Background, VAlign_Fill);
	auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->SetContent(Body);
	auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Body->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 24));
	auto* Heading = ReadingLabel(WidgetTree, NAME_None, 22, LOCTEXT("HistoryHeading", "历史记录    ·    最新在前"));
	auto* HeadingSlot = Header->AddChildToHorizontalBox(Heading);
	HeadingSlot->SetSize(ESlateSizeRule::Fill);
	HeadingSlot->SetVerticalAlignment(VAlign_Center);
	Header->AddChild(BackButton);
	Transcript = WidgetTree->ConstructWidget<UScrollBox>();
	Body->AddChildToVerticalBox(Transcript)->SetSize(ESlateSizeRule::Fill);
	Transcript->AddChild(HistoryText);
	WrapReadingText(HistoryText);
	BaseSize = HistoryText->GetFont().Size;
}

void UAdventureDialogueWidget::BuildLayout()
{
	if (!bUseTemplateLayout || !Cast<UVerticalBox>(DialogueBody) || !Cast<UVerticalBox>(ChoicesPanel) || !LineText || !ContinueButton)
	{
		return;
	}

	// Reuse the actual bound controls so designer fonts, button styles, and event bindings survive.
	auto* Body = CastChecked<UVerticalBox>(DialogueBody);
	Body->ClearChildren();
	auto* Root = ReadingColumn(WidgetTree, Body, VAlign_Bottom);
	if (!DialogueBackground)
	{
		DialogueBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DialogueBackground"));
		DialogueBackground->SetBrushColor(FLinearColor(.012f, .02f, .04f, .85f));
	}
	Body->AddChildToVerticalBox(DialogueBackground)->SetSize(ESlateSizeRule::Fill);
	DialogueBackground->SetPadding(FMargin(30, 20));
	auto* Content = WidgetTree->ConstructWidget<UVerticalBox>();
	DialogueBackground->SetContent(Content);

	// Pin the actions even when a narrator has no name or a long line needs scrolling.
	auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Content->AddChildToVerticalBox(Header)->SetPadding(FMargin(0, 0, 0, 8));
	auto* SpeakerColumn = WidgetTree->ConstructWidget<USizeBox>();
	if (SpeakerText)
	{
		SpeakerText->SetAutoWrapText(true);
		SpeakerColumn->SetContent(SpeakerText);
	}
	auto* SpeakerSlot = Header->AddChildToHorizontalBox(SpeakerColumn);
	SpeakerSlot->SetSize(ESlateSizeRule::Fill);
	SpeakerSlot->SetVerticalAlignment(VAlign_Center);
	NavigationHint = ReadingLabel(WidgetTree, NAME_None, 16);
	Header->AddChildToHorizontalBox(NavigationHint)->SetVerticalAlignment(VAlign_Center);
	Header->AddChildToHorizontalBox(ContinueButton)->SetPadding(FMargin(16, 0, 0, 0));
	if (HistoryButton) Header->AddChildToHorizontalBox(HistoryButton)->SetPadding(FMargin(16, 0, 0, 0));

	WrapReadingText(LineText);
	LineText->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, .8f));
	LineText->SetShadowOffset(FVector2D(1, 1));
	// Player screens can be letterboxed. Give the choice list the remaining space
	// inside the actual player rect, even when both lists reach their height limits.
	TextScroll = ReadingScroll(WidgetTree, Content, LineText, 186.f, ESlateSizeRule::Automatic);
	ChoiceScroll = ReadingScroll(WidgetTree, Content, ChoicesPanel, 340.f, ESlateSizeRule::Fill);
	if (HistoryPanel && HistoryPanel->HistoryText && HistoryPanel->BackButton)
	{
		if (!HistoryPanel->Transcript) HistoryPanel->BuildLayout();
		Root->AddChild(HistoryPanel);
	}
}

#undef LOCTEXT_NAMESPACE
