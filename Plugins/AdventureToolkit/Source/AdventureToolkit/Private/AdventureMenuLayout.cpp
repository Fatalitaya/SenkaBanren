#include "AdventureMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"

namespace AdventureLayout
{
	const FLinearColor Surface(.013f,.029f,.048f,.97f);
	const FLinearColor Ink(.91f,.96f,1.f);
	const FLinearColor Muted(.52f,.68f,.78f);
	const FLinearColor Accent(.22f,.85f,.98f);
	const FSlateChildSize Fill(ESlateSizeRule::Fill);

	void Type(UTextBlock* Text, int32 Size, FLinearColor Color, bool bWrap = false)
	{
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = Size;
		Text->SetFont(Font);
		Text->SetColorAndOpacity(Color);
		Text->SetAutoWrapText(bWrap);
		Text->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		Text->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (!bWrap)
		{
			Text->SetClipping(EWidgetClipping::ClipToBounds);
			Text->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		}
	}

	void SurfaceStyle(UBorder* Box, const FLinearColor& Color, FMargin Padding)
	{
		Box->SetBrush(FSlateColorBrush(FLinearColor::White));
		Box->SetBrushColor(Color);
		Box->SetPadding(Padding);
		Box->SetHorizontalAlignment(HAlign_Fill);
		Box->SetVerticalAlignment(VAlign_Fill);
	}

	UOverlaySlot* Layer(UOverlay* Parent, UWidget* Widget, EHorizontalAlignment H = HAlign_Fill,
		EVerticalAlignment V = VAlign_Fill, FMargin Padding = FMargin(0))
	{
		auto* Slot = Parent->AddChildToOverlay(Widget);
		Slot->SetHorizontalAlignment(H);
		Slot->SetVerticalAlignment(V);
		Slot->SetPadding(Padding);
		return Slot;
	}

	UHorizontalBoxSlot* Cell(UHorizontalBox* Box, UWidget* Child, bool bFill, FMargin Padding = FMargin(0))
	{
		auto* Slot = Box->AddChildToHorizontalBox(Child);
		if (bFill) Slot->SetSize(Fill);
		Slot->SetVerticalAlignment(VAlign_Center);
		Slot->SetPadding(Padding);
		return Slot;
	}

	void Button(UButton* Target, UWidget* Content, FMargin Padding)
	{
		FButtonStyle Style = Target->GetStyle();
		Style.SetNormal(FSlateColorBrush(FLinearColor::White))
			.SetHovered(FSlateColorBrush(FLinearColor(1.6f,1.65f,1.7f)))
			.SetPressed(FSlateColorBrush(FLinearColor(.68f,.8f,.92f)))
			.SetNormalPadding(0).SetPressedPadding(0);
		Target->SetStyle(Style);
		auto* Slot = CastChecked<UButtonSlot>(Target->SetContent(Content));
		Slot->SetHorizontalAlignment(HAlign_Fill);
		Slot->SetVerticalAlignment(VAlign_Center);
		Slot->SetPadding(Padding);
	}
}

void UAdventureMenuWidget::NativeOnInitialized()
{
	using namespace AdventureLayout;
	CardColumns = FMath::Max(1, SaveColumns);
	if (!bUseTemplateLayout)
	{
		Super::NativeOnInitialized();
		return;
	}

	auto* Root = WidgetTree->ConstructWidget<UOverlay>();
	WidgetTree->RootWidget = Root;
	if (Poster) Layer(Root, Poster);
	Shade->ClearChildren();
	SurfaceStyle(Shade, FLinearColor(.002f,.006f,.013f,.62f), 0);
	Layer(Root, Shade);

	HomeWidth = WidgetTree->ConstructWidget<USizeBox>();
	Layer(Root, HomeWidth, HAlign_Left, VAlign_Center);
	HomeWidth->SetContent(Home);
	SurfaceStyle(Home, Surface, FMargin(36,32));
	HomeScroll = WidgetTree->ConstructWidget<UScrollBox>();
	HomeScroll->SetAllowOverscroll(false);
	Home->SetContent(HomeScroll);
	auto* Stack = WidgetTree->ConstructWidget<UVerticalBox>();
	HomeScroll->AddChild(Stack);
	Type(Kicker, 18, Accent, true);
	Type(Title, 42, Ink, true);
	Stack->AddChildToVerticalBox(Kicker);
	Stack->AddChildToVerticalBox(Title)->SetPadding(FMargin(0,6,0,24));
	Stack->AddChildToVerticalBox(Options);
	HomeHint = WidgetTree->ConstructWidget<UTextBlock>();
	Type(HomeHint, 17, Muted, true);
	Stack->AddChildToVerticalBox(HomeHint)->SetPadding(FMargin(0,18,0,0));

	// A bounded reading width keeps the header and actions close on ultrawide displays.
	auto* Bounds = WidgetTree->ConstructWidget<USizeBox>();
	Bounds->SetWidthOverride(1584);
	Layer(Root, Bounds, HAlign_Center, VAlign_Fill, FMargin(40,68));
	Bounds->SetContent(Page);
	SurfaceStyle(Page, Surface, FMargin(38,30));
	auto* Sheet = WidgetTree->ConstructWidget<UVerticalBox>();
	Page->SetContent(Sheet);
	auto* Header = WidgetTree->ConstructWidget<UHorizontalBox>();
	Type(Heading, 34, Ink, true);
	Cell(Header, Heading, true, FMargin(0,0,20,0));
	Cell(Header, Tabs, false);
	Sheet->AddChildToVerticalBox(Header)->SetPadding(FMargin(0,0,0,20));
	Scroll->ClearChildren();
	Scroll->SetAllowOverscroll(false);
	Scroll->SetScrollbarThickness(FVector2D(7,7));
	Scroll->SetScrollbarPadding(FMargin(8,0,0,0));
	Scroll->AddChild(Rows);
	Scroll->AddChild(Cards);
	Cards->SetMinDesiredSlotWidth(0);
	Cards->SetMinDesiredSlotHeight(196);
	Cards->SetSlotPadding(FMargin(6));
	Sheet->AddChildToVerticalBox(Scroll)->SetSize(Fill);
	auto* Actions = WidgetTree->ConstructWidget<UHorizontalBox>();
	Type(Notes, 19, Muted, true);
	Cell(Actions, Notes, true, FMargin(0,0,20,0));
	Cell(Actions, Footer, false);
	Sheet->AddChildToVerticalBox(Actions)->SetPadding(FMargin(0,20,0,0));

	auto* Shortcuts = WidgetTree->ConstructWidget<UScaleBox>();
	Shortcuts->SetStretch(EStretch::ScaleToFit);
	Shortcuts->SetStretchDirection(EStretchDirection::DownOnly);
	Shortcuts->SetContent(QuickBar);
	Layer(Root, Shortcuts, HAlign_Right, VAlign_Top, FMargin(28,16));

	Type(Message, 19, Ink);
	Message->SetWrapTextAt(780);
	SurfaceStyle(Banner, FLinearColor(.018f,.13f,.18f,.99f), FMargin(22,9));
	Banner->SetContent(Message);
	Layer(Root, Banner, HAlign_Center, VAlign_Top, FMargin(24,10));
	Super::NativeOnInitialized();
}

void UAdventureMenuWidget::LayoutHome(bool bModal, const FString& Hint)
{
	if (!HomeWidth) return;
	auto* Position = CastChecked<UOverlaySlot>(HomeWidth->Slot);
	Position->SetHorizontalAlignment(bModal ? HAlign_Center : HAlign_Left);
	Position->SetPadding(FMargin(bModal ? 36 : 86, 52));
	HomeWidth->SetWidthOverride(bModal ? 620 : 510);
	HomeHint->SetText(FText::FromString(Hint));
	HomeScroll->ScrollToStart();
}

void UAdventureMenuWidget::FitCards()
{
	if (!bUseTemplateLayout) return;
	const float Width = Cards->GetCachedGeometry().GetLocalSize().X;
	if (Width <= 0) return;
	const int32 Columns = FMath::Clamp(FMath::FloorToInt(Width/590.f), 1, FMath::Max(1, SaveColumns));
	if (Columns == CardColumns) return;
	CardColumns = Columns;
	for (int32 I = 0; I < Cards->GetChildrenCount(); ++I)
	{
		auto* Cell = CastChecked<UUniformGridSlot>(Cards->GetChildAt(I)->Slot);
		Cell->SetRow(I / Columns);
		Cell->SetColumn(I % Columns);
	}
}

void UAdventureControlWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Label) NormalTextColor = Label->GetColorAndOpacity();
	if (Select) NormalButtonTint = Select->GetBackgroundColor();
}

void UAdventureControlWidget::Arrange(EAdventureLayout Layout)
{
	using namespace AdventureLayout;
	if (!bUseTemplateLayout) return;
	const bool bRow = Layout == EAdventureLayout::Setting;
	const bool bSave = Layout == EAdventureLayout::Save;
	const bool bHistory = Layout == EAdventureLayout::History;
	const bool bShortcut = Layout == EAdventureLayout::Shortcut;
	const bool bCommand = Layout == EAdventureLayout::Command;
	const bool bRoute = Layout == EAdventureLayout::Route;
	const bool bCompact = bShortcut || bCommand;
	const bool bInline = bCompact || bRow;
	NormalTextColor = Ink;
	NormalButtonTint = bHistory ? FLinearColor(.025f,.046f,.069f) : FLinearColor(.041f,.079f,.117f,.97f);
	Select->SetBackgroundColor(NormalButtonTint);
	Secondary->SetBackgroundColor(FLinearColor(.06f,.102f,.146f));
	Type(Label, bRoute || bShortcut ? 19 : 22, Ink, bHistory || bSave || Layout == EAdventureLayout::Home);
	Type(Detail, bRoute || bShortcut ? 16 : bRow ? 21 : 18, bInline ? Accent : Muted, !bInline && !bRoute);
	Type(SecondaryLabel, 19, bSave ? FLinearColor(1.f,.67f,.61f) : Ink);

	auto* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
	WidgetTree->RootWidget = Line;
	auto* Main = WidgetTree->ConstructWidget<UOverlay>();
	Cell(Line, Main, true)->SetVerticalAlignment(VAlign_Fill);
	Layer(Main, Select);
	auto* Content = WidgetTree->ConstructWidget<UHorizontalBox>();
	const FMargin Inset = bRoute ? FMargin(14,8) : bCompact ? FMargin(16,10) : FMargin(22,13);
	Button(Select, Content, Inset);
	if (bSave)
	{
		PreviewBox = WidgetTree->ConstructWidget<USizeBox>();
		PreviewBox->SetWidthOverride(176);
		PreviewBox->SetHeightOverride(99);
		PreviewBox->SetContent(Preview);
		PreviewBox->SetVisibility(ESlateVisibility::Collapsed);
		Cell(Content, PreviewBox, false, FMargin(0,0,20,0));
	}
	if (bInline)
	{
		Cell(Content, Label, bRow);
		Detail->SetJustification(ETextJustify::Right);
		Cell(Content, Detail, bRow, FMargin(12,0,0,0));
	}
	else
	{
		auto* Texts = WidgetTree->ConstructWidget<UVerticalBox>();
		Cell(Content, Texts, true);
		Texts->AddChildToVerticalBox(Label);
		Texts->AddChildToVerticalBox(Detail)->SetPadding(FMargin(0,5,0,0));
	}
	if (bRow)
	{
		Cell(Line, Volume, true, FMargin(22,0));
		Volume->SetIndentHandle(false);
	}
	SecondaryLabel->SetJustification(ETextJustify::Center);
	SecondaryLabel->SetMinDesiredWidth(bRow ? 104 : 38);
	Button(Secondary, SecondaryLabel, FMargin(15,12));
	Cell(Line, Secondary, false, FMargin(8,0,0,0))->SetVerticalAlignment(bSave ? VAlign_Center : VAlign_Fill);

	// Underline = persistent state. Leading bar = keyboard focus.
	ActiveMark = WidgetTree->ConstructWidget<UBorder>();
	FocusMark = WidgetTree->ConstructWidget<UBorder>();
	SurfaceStyle(ActiveMark, Accent, FMargin(0,1.5f));
	SurfaceStyle(FocusMark, Accent, FMargin(2.5f,0));
	Layer(Main, ActiveMark, HAlign_Fill, VAlign_Bottom);
	Layer(Main, FocusMark, HAlign_Left, VAlign_Fill);
	SetActive(false);
	FocusMark->SetVisibility(ESlateVisibility::Collapsed);
}

void UAdventureControlWidget::SetActive(bool bActive)
{
	if (ActiveMark) ActiveMark->SetVisibility(bActive ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	else if (bActive) Label->SetText(FText::Format(NSLOCTEXT("AdventureMenu", "Active", "●  {0}"), Label->GetText()));
}

void UAdventureControlWidget::SetPreview(UTexture2D* Image)
{
	if (!Image) return;
	Preview->SetBrushFromTexture(Image);
	Preview->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (PreviewBox) PreviewBox->SetVisibility(ESlateVisibility::HitTestInvisible);
}
