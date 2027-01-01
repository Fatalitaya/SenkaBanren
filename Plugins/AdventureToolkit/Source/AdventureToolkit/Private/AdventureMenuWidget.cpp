#include "AdventureMenuWidget.h"
#include "AdventureGameMode.h"
#include "AdventureDialogueWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Kismet/KismetSystemLibrary.h"

void UAdventureControlWidget::StyleSelection_Implementation(bool bSelected)
{
	if (FocusMark) FocusMark->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Label->SetColorAndOpacity(bSelected ? FocusedTextColor : NormalTextColor);
	const FLinearColor Focused = bUseTemplateLayout ? FLinearColor(.047f,.144f,.22f) * FocusedButtonTint : FocusedButtonTint;
	Select->SetBackgroundColor(bSelected ? Focused : NormalButtonTint);
}

FString AAdventurePlayerController::KeyName(EAdventureKey Key) const
{
	const FKey& Bound = Library->Settings.Keys[int32(Key)];
	if (Bound == EKeys::Escape) return TEXT("Esc");
	if (Bound == EKeys::SpaceBar) return TEXT("Space");
	if (Bound == EKeys::Enter) return TEXT("Enter");
	if (Bound == EKeys::Left) return TEXT("←");
	if (Bound == EKeys::Right) return TEXT("→");
	if (Bound == EKeys::Up) return TEXT("↑");
	if (Bound == EKeys::Down) return TEXT("↓");
	return Bound.GetDisplayName(true).ToString();
}

FText UAdventureMenuWidget::FormatLabel_Implementation(const FText& Caption) const
{
	return Caption;
}

void UAdventureControlWidget::Click()
{
	if (FocusItem) FocusItem();
	if (Action) Action(0);
}

void UAdventureControlWidget::AltClick()
{
	if (FocusItem) FocusItem();
	if (Extra) Extra();
}

void UAdventureControlWidget::Changed(float Value)
{
	if (FocusItem) FocusItem();
	if (Adjust) Adjust(Value);
}

namespace
{
	void Show(UWidget* Item, bool bVisible)
	{
		Item->SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	void Text(UTextBlock* Item, const FString& Value)
	{
		Item->SetText(FText::FromString(Value));
	}

}

UAdventureControlWidget* AAdventurePlayerController::Add(UPanelWidget* Box,const FString& Label,TFunction<void()> Action,const FString& Description)
{
	auto Class = Menu->ControlClass;
	const bool bRoute = Screen == EAdventureScreen::Routes && Box != Menu->Footer;
	if (Box == Menu->QuickBar && Menu->QuickControlClass) Class = Menu->QuickControlClass;
	if ((Box == Menu->Rows || bRoute) && Menu->RowClass) Class = Menu->RowClass;
	if (Box == Menu->Cards && Menu->SaveCardClass) Class = Menu->SaveCardClass;
	auto* Row = CreateWidget<UAdventureControlWidget>(this,Class);
	EAdventureLayout Layout = EAdventureLayout::Command;
	if (bRoute) Layout = EAdventureLayout::Route;
	else if (Box == Menu->Rows) Layout = Screen == EAdventureScreen::History ? EAdventureLayout::History : EAdventureLayout::Setting;
	else if (Box == Menu->Options) Layout = EAdventureLayout::Home;
	else if (Box == Menu->QuickBar) Layout = EAdventureLayout::Shortcut;
	else if (Box == Menu->Cards) Layout = EAdventureLayout::Save;
	Row->Arrange(Layout);
	Row->Label->SetText(Menu->FormatLabel(FText::FromString(Label)));
	Text(Row->Detail,Description);
	Show(Row->Detail,!Description.IsEmpty());
	Show(Row->Preview,false);
	Show(Row->Volume,false);
	Show(Row->Secondary,false);
	if (Box != Menu->QuickBar)
	{
		Row->FocusItem = [this,Row]()
		{
			const int32 Index = Items.IndexOfByKey(Row);
			if (Index != INDEX_NONE && Index != Selected)
			{
				Selected = Index;
				Highlight();
			}
		};
	}
	if (Action)
	{
		Row->Action = [Call = MoveTemp(Action)](int32){ Call(); };
		Row->Select->OnClicked.AddDynamic(Row,&UAdventureControlWidget::Click);
		if (Box != Menu->QuickBar) Items.Add(Row);
	}
	else Row->Select->SetIsEnabled(false);
	if (Box == Menu->Cards)
	{
		const int32 I = Box->GetChildrenCount();
		const int32 Columns = Menu->CardColumns;
		auto* Cell = Menu->Cards->AddChildToUniformGrid(Row,I/Columns,I%Columns);
		Cell->SetHorizontalAlignment(HAlign_Fill);
		Cell->SetVerticalAlignment(VAlign_Fill);
		if (auto* Slot = Cast<UHorizontalBoxSlot>(Row->Select->Slot)) Slot->SetVerticalAlignment(VAlign_Fill);
	}
	else
	{
		auto* Added = Box->AddChild(Row);
		if (Menu->bUseTemplateLayout)
		{
			if (auto* Line = Cast<UVerticalBoxSlot>(Added)) Line->SetPadding(FMargin(0,0,0,7));
			if (auto* Button = Cast<UHorizontalBoxSlot>(Added))
			{
				const int32 Index = Box->GetChildrenCount()-1;
				const bool bGroup = Box == Menu->QuickBar && (Index == 2 || Index == 6);
				Button->SetPadding(FMargin(Index == 0 ? 0 : bGroup ? 18 : 6,0,0,0));
			}
		}
	}
	return Row;
}

void AAdventurePlayerController::Secondary(UAdventureControlWidget* Row,const FString& Label,TFunction<void()> Action)
{
	Row->Extra = MoveTemp(Action);
	if (!Row->Action) Items.Add(Row);
	Row->Secondary->SetVisibility(ESlateVisibility::Visible);
	Text(Row->SecondaryLabel,Label);
	Row->Secondary->OnClicked.AddDynamic(Row,&UAdventureControlWidget::AltClick);
}

void AAdventurePlayerController::Highlight()
{
	for (int32 I=0; I<Items.Num(); ++I)
	{
		Items[I]->StyleSelection(I == Selected);
	}
}

void AAdventurePlayerController::Navigate(int32 Direction, bool bHorizontal)
{
	if (Screen == EAdventureScreen::History)
	{
		Menu->Scroll->SetScrollOffset(Menu->Scroll->GetScrollOffset() + Direction*100);
		return;
	}
	if (Items.IsEmpty()) return;
	auto* Current = Items[Selected].Get();
	int32 Next = (Selected + Direction + Items.Num()) % Items.Num();
	if (Screen == EAdventureScreen::Routes)
	{
		Next = RouteNeighbor(Direction, bHorizontal);
	}
	else if (!bHorizontal && Current->GetParent() == Menu->Tabs)
		Next = Direction > 0 ? Menu->Tabs->GetChildrenCount() : Items.Num()-1;
	else if (!bHorizontal && Items[Next]->GetParent() == Menu->Tabs)
		Next = Screen == EAdventureScreen::Load ? int32(Category) : Tab;
	if (!bHorizontal && Current->GetParent() == Menu->Cards && Menu->CardColumns > 1)
	{
		// Move by visual row, skipping empty slots in load mode.
		const int32 Count = Menu->Cards->GetChildrenCount();
		const int32 Columns = Menu->CardColumns;
		const int32 Start = Menu->Cards->GetChildIndex(Current);
		const int32 Col = Start % Columns;
		Next = Selected;
		for (int32 I = Start + Direction*Columns; I >= 0 && I-Col < Count; I += Direction*Columns)
		{
			for (int32 D = 0; D < Columns; ++D)
			{
				const int32 Index = I-Col + (Col+D)%Columns;
				const int32 Found = Items.IndexOfByKey(Cast<UAdventureControlWidget>(Menu->Cards->GetChildAt(Index)));
				if (Found != INDEX_NONE) { Next = Found; break; }
			}
			if (Next != Selected) break;
		}
		if (Next == Selected)
		{
			do Next = (Next+Direction+Items.Num())%Items.Num();
			while (Next != Selected && Items[Next]->GetParent() == Menu->Cards);
		}
	}
	Selected = Next;
	Highlight();
	const auto* Parent = Items[Selected]->GetParent();
	if (Screen == EAdventureScreen::Routes && Parent != Menu->Footer) RevealRoute(Items[Selected]);
	else if (Parent == Menu->Rows || Parent == Menu->Cards) Menu->Scroll->ScrollWidgetIntoView(Items[Selected]);
	else if (Parent == Menu->Options && Menu->HomeScroll) Menu->HomeScroll->ScrollWidgetIntoView(Items[Selected]);
}

void AAdventurePlayerController::Toast(const FString& Message)
{
	Text(Menu->Message,Message);
	Menu->Banner->SetVisibility(ESlateVisibility::HitTestInvisible);
	HideNoticeAt = FPlatformTime::Seconds()+2;
}

void AAdventurePlayerController::Open(EAdventureScreen Target)
{
	// Returning from a cancelled or expired display preview must not skip first-run setup.
	if (Target == EAdventureScreen::Title && !Library->HasPreferences()) Target = EAdventureScreen::SetupDisplay;
	if (Target == EAdventureScreen::Settings)
	{
		// A manual window resize updates UE's settings outside the menu. Use that size for rollback.
		Library->Settings.ReadVideo();
		Draft = Library->Settings;
		Resolutions.Reset();
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
		Resolutions.AddUnique(Draft.Resolution);
		Tab = 0;
	}
	if (Screen != EAdventureScreen::Video && (Target == EAdventureScreen::Save || Target == EAdventureScreen::Load))
	{
		Category = EAdventureRecordType::Manual;
		Page = 0;
	}
	if (Screen == EAdventureScreen::Play || Screen == EAdventureScreen::Pause || Screen == EAdventureScreen::Title) Origin = Screen;
	if (Target == EAdventureScreen::Routes && Screen != EAdventureScreen::Snapshots && Screen != EAdventureScreen::Video)
		RouteChapter = Library->Chapter->GetChapterId();
	Screen = Target;
	if (Story)
	{
		Story->SetReadingPaused(Target != EAdventureScreen::Play);
		Show(Story->GetPanel(),Target == EAdventureScreen::Play);
	}
	Draw();
}

void AAdventurePlayerController::Ask(const FString& Question,TFunction<void()> Action)
{
	PromptSelection = Selected;
	PromptScroll = Menu->Scroll->GetScrollOffset();
	Previous = Screen;
	Prompt = Question;
	Proceed = MoveTemp(Action);
	Screen = EAdventureScreen::Prompt;
	Draw();
}

void AAdventurePlayerController::DismissPrompt()
{
	Proceed = nullptr;
	Screen = Previous;
	Selected = PromptSelection;
	Draw(true);
	Menu->Scroll->SetScrollOffset(PromptScroll);
}

void AAdventurePlayerController::Confirm()
{
	auto Response = MoveTemp(Proceed);
	DismissPrompt();
	if (Response) Response();
}

void AAdventurePlayerController::Back()
{
	if (bReturnAfterSave) return;
	switch (Screen)
	{
	case EAdventureScreen::Title: return;
	case EAdventureScreen::SetupDisplay: return;
	case EAdventureScreen::SetupAspect: Open(EAdventureScreen::SetupDisplay); return;
	case EAdventureScreen::SetupQuality: Open(EAdventureScreen::SetupAspect); return;
	case EAdventureScreen::Snapshots: Open(EAdventureScreen::Routes); return;
	case EAdventureScreen::Play: Open(EAdventureScreen::Pause); return;
	case EAdventureScreen::Pause: Open(EAdventureScreen::Play); return;
	case EAdventureScreen::Prompt:
		DismissPrompt();
		return;
	case EAdventureScreen::Video: Library->ConfirmDisplay(false); ReturnFromPreview(); return;
	case EAdventureScreen::Settings:
		Listening = INDEX_NONE;
		Library->StopPreview();
		Library->Mix(Library->Settings);
		break;
	default: break;
	}
	Open(Origin);
}

void AAdventurePlayerController::Draw(bool bKeepFocus)
{
	bRefreshSlots = false;
	Items.Reset();
	for (UPanelWidget* Box : TArray<UPanelWidget*>{Menu->Options, Menu->Tabs, Menu->Rows, Menu->Cards, Menu->Footer, Menu->QuickBar})
		Box->ClearChildren();
	Menu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	Menu->GetRootWidget()->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	const bool bPlay = Screen == EAdventureScreen::Play;
	const bool bSetup = IsSettingUp();
	const bool bHome = bSetup || Screen == EAdventureScreen::Title || Screen == EAdventureScreen::Pause ||
		Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Video || Screen == EAdventureScreen::Restart;
	if (Menu->Poster) Show(Menu->Poster,!Story);
	const bool bTitleScene = !Menu->Poster && (bSetup || Screen == EAdventureScreen::Title);
	Show(Menu->Shade,!bPlay && !bTitleScene);
	Show(Menu->Home,bHome);
	Show(Menu->Page,!bHome && !bPlay);
	Show(Menu->Cards, Screen == EAdventureScreen::Save || Screen == EAdventureScreen::Load);
	Show(Menu->QuickBar,bPlay);
	if (Menu->bUseTemplateLayout)
	{
		// Notices stay below the toolbar in play and above the sheet on menu screens.
		CastChecked<UOverlaySlot>(Menu->Banner->Slot)->SetPadding(FMargin(24,bPlay ? 80 : 10,24,0));
	}
	Menu->Banner->SetVisibility(HideNoticeAt > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Text(Menu->Notes,TEXT(""));
	if (!bKeepFocus)
	{
		Selected = 0;
		Menu->Scroll->ScrollToStart();
	}
	if (bPlay) DrawBar();
	else if (bSetup) DrawSetup();
	else if (bHome) DrawHome();
	else
	{
		if (Screen == EAdventureScreen::Settings) DrawSettings();
		else if (Screen == EAdventureScreen::Save || Screen == EAdventureScreen::Load) DrawSlots();
		else if (Screen == EAdventureScreen::Snapshots) DrawSnapshots();
		else if (Screen == EAdventureScreen::Routes) DrawRoutes(bKeepFocus);
		else
		{
			Text(Menu->Heading,TEXT("历史记录"));
			const auto& Log = Story->GetState().History;
			Text(Menu->Notes, Log.IsEmpty() ? TEXT("暂无对话记录") :
				FString::Printf(TEXT("最近 %d 条   ·   最新在前     %s %s"), Log.Num(), *KeyName(EAdventureKey::Cancel),
					Origin == EAdventureScreen::Pause ? TEXT("返回暂停菜单") : TEXT("返回对话")));
			for (int32 I=Log.Num()-1; I>=0; --I)
			{
				auto* Entry = Add(Menu->Rows,Log[I],nullptr);
				Entry->Select->SetIsEnabled(true);
				Entry->Select->SetVisibility(ESlateVisibility::HitTestInvisible);
				Entry->Label->SetAutoWrapText(true);
				if (Entry->bUseTemplateLayout)
				{
					auto Font = Entry->Label->GetFont();
					Font.Size = FMath::RoundToInt(Font.Size * Library->Settings.Font * .01f);
					Entry->Label->SetFont(Font);
				}
			}
		}
		Add(Menu->Footer,Screen == EAdventureScreen::Settings ? TEXT("取消") : TEXT("返回"),[this](){ Back(); });
	}
	if (bHome)
	{
		const bool bModal = Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Video || Screen == EAdventureScreen::Restart;
		FString Hint = FString::Printf(TEXT("%s / %s 选择      %s 确认"), *KeyName(EAdventureKey::Up), *KeyName(EAdventureKey::Down), *KeyName(EAdventureKey::Accept));
		if (Screen != EAdventureScreen::Title && Screen != EAdventureScreen::SetupDisplay)
			Hint += FString::Printf(TEXT("      %s 返回"), *KeyName(EAdventureKey::Cancel));
		Menu->LayoutHome(bModal, Hint);
	}
	Show(Menu->Tabs, Menu->Tabs->GetChildrenCount() > 0);
	if (!bKeepFocus && Menu->Tabs->GetChildrenCount())
		Selected = Screen == EAdventureScreen::Load ? int32(Category) : Tab;
	Selected = FMath::Clamp(Selected,0,FMath::Max(0,Items.Num()-1));
	Highlight();
	Menu->OnScreenBuilt(Screen);
}

void AAdventurePlayerController::DrawHome()
{
	auto* Box = Menu->Options.Get();
	auto Cancel = [this](){ Back(); };
	Menu->Kicker->SetText(Menu->Subtitle);
	Menu->Title->SetText(Menu->TitleOverride.IsEmpty() ? Library->Chapter->Title : Menu->TitleOverride);
	if (Screen == EAdventureScreen::Restart)
	{
		Text(Menu->Kicker,Library->Settings.bUseLumenRT ? TEXT("切换至 DX12 硬件光追") : TEXT("切换至 DX11"));
		Text(Menu->Title,TEXT("重启游戏？"));
		Add(Box,TEXT("立即重启"),[this](){ RestartGame(); });
		Add(Box,TEXT("下次启动时生效"),Cancel);
		return;
	}
	if (Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Video)
	{
		const bool bVideo = Screen == EAdventureScreen::Video;
		if (!bVideo) Text(Menu->Kicker, TEXT("确认操作"));
		Text(Menu->Title,bVideo ? TEXT("保留显示设置？") : Prompt);
		Menu->Title->SetAutoWrapText(true);
		Add(Box,bVideo ? TEXT("恢复原设置") : TEXT("取消"),Cancel);
		Add(Box,bVideo ? TEXT("保留设置") : TEXT("确认"),[this,bVideo]()
		{
			if (bVideo)
			{
				Library->ConfirmDisplay(true);
				FinishSettings();
			}
			else Confirm();
		});
		return;
	}
	if (Screen == EAdventureScreen::Title)
	{
		TFunction<void()> Continue;
		const FAdventureSlot Recent = Library->MostRecent();
		if (Recent.Valid()) Continue = [this]()
		{
			if (!Library->ContinueGame()) { Toast(TEXT("未找到有效存档")); Draw(); }
		};
		const FString Last = Recent.Valid() ? (Recent.SavedAt + (FDateTime::Now() - FDateTime::UtcNow())).ToString(TEXT("%Y-%m-%d  %H:%M")) : TEXT("暂无可用存档");
		Add(Box,TEXT("继续游戏"),MoveTemp(Continue),Last);
		Add(Box,TEXT("开始游戏"),[this](){ Library->NewGame(); });
	}
	else
	{
		Menu->Kicker->SetText(Library->Chapter->Title);
		Text(Menu->Title,Library->IsReplaying() ? TEXT("回放暂停") : TEXT("暂停"));
		Add(Box,TEXT("返回游戏"),Cancel);
		Add(Box,TEXT("保存游戏"),[this](){ Open(EAdventureScreen::Save); });
	}
	Add(Box,TEXT("读取存档"),[this](){ Open(EAdventureScreen::Load); });
	if (Story) Add(Box,TEXT("历史记录"),[this](){ History(); });
	Add(Box,TEXT("剧情路线"),[this](){ Open(EAdventureScreen::Routes); });
	Add(Box,TEXT("系统设置"),[this](){ Open(EAdventureScreen::Settings); });
	if (Story) Add(Box,TEXT("返回标题"),[this](){ ReturnToTitle(); });
	else Add(Box,TEXT("退出游戏"),[this]()
	{
		Ask(TEXT("退出游戏？"),[this](){ UKismetSystemLibrary::QuitGame(this,this,EQuitPreference::Quit,false); });
	});
}

void AAdventurePlayerController::DrawBar()
{
	bLastAuto = Story->bAutoRead;
	bLastSkip = Story->bFastForward;
	Menu->QuickBar->ClearChildren();
	auto Button = [this](const FString& Label,EAdventureKey Key)
	{
		const auto Binding = Key == EAdventureKey::Back ? EAdventureKey::Cancel : Key;
		auto* Row = Add(Menu->QuickBar,Label,[this,Key](){ Press(Key); },KeyName(Binding));
		Row->SetActive((Key == EAdventureKey::Auto && bLastAuto) || (Key == EAdventureKey::Skip && bLastSkip));
	};
	Button(bLastAuto ? TEXT("停止自动") : TEXT("自动"),EAdventureKey::Auto);
	Button(bLastSkip ? TEXT("停止快进") : TEXT("快进"),EAdventureKey::Skip);
	Button(TEXT("快存"),EAdventureKey::QuickSave);
	Button(TEXT("快读"),EAdventureKey::QuickLoad);
	Button(TEXT("保存"),EAdventureKey::Save);
	Button(TEXT("读取"),EAdventureKey::Load);
	Button(TEXT("路线"),EAdventureKey::Routes);
	Button(TEXT("隐藏"),EAdventureKey::Hide);
	Button(TEXT("菜单"),EAdventureKey::Back);
}

void AAdventurePlayerController::DrawSlots()
{
	const bool bSave = Screen == EAdventureScreen::Save;
	Text(Menu->Heading,bSave ? TEXT("保存游戏") : TEXT("读取存档"));
	if (!bSave)
	{
		static const TCHAR* Names[] = {TEXT("手动"),TEXT("快速"),TEXT("自动")};
		for (int32 I=0; I<3; ++I)
		{
			auto* Item = Add(Menu->Tabs,Names[I],[this,I](){ Category = EAdventureRecordType(I); Page=0; Draw(); });
			Item->SetActive(int32(Category) == I);
		}
	}
	for (int32 I=Page*6; I<FMath::Min(Page*6+6,UAdventureSaveSubsystem::Count(Category)); ++I)
	{
		const auto& Slot = *Library->Find(Category,I);
		FString Label = FString::Printf(TEXT("%02d    "),I+1);
		FString Details;
		if (Slot.Valid())
		{
			Label += Slot.Title;
			const int32 Duration = int32(Slot.State.PlaySeconds);
			const auto LocalTime = Slot.SavedAt + (FDateTime::Now()-FDateTime::UtcNow());
			Details = FString::Printf(TEXT("%s    %02d:%02d:%02d\n%s"),*LocalTime.ToString(TEXT("%Y-%m-%d  %H:%M")),Duration/3600,Duration/60%60,Duration%60,*Slot.Line);
		}
		else Label += Slot.bExists ? Slot.Error : TEXT("空存档");
		TFunction<void()> Action;
		if (bSave && (!Slot.bExists || (Slot.Valid() && !Library->IsReplaying()))) Action = [this,I]()
		{
			auto Save = [this,I]()
			{
				if (!Library->SaveSlot(Category,I,true)) Toast(TEXT("正在保存，请稍候"));
			};
			if (Library->Find(Category,I)->bExists) Ask(FString::Printf(TEXT("覆盖存档 %02d？"),I+1),Save);
			else Save();
		};
		else if (!bSave && Slot.Valid()) Action = [this,I]()
		{
			if (!Library->LoadSlot(Category,I)) { Toast(TEXT("暂时无法读取此存档")); Draw(true); }
		};
		auto* Row = Add(Menu->Cards,Label,MoveTemp(Action),Details);
		Row->Label->SetAutoWrapText(true);
		if (Slot.bExists)
		{
			Secondary(Row,TEXT("删除"),[this,I]()
			{
				Ask(FString::Printf(TEXT("永久删除存档 %02d？"),I+1),[this,I]()
				{
					if (!Library->DeleteSlot(Category,I)) Toast(TEXT("删除失败"));
					Draw();
				});
			});
		}
		if (!Slot.Thumbnail.IsEmpty())
		{
			Row->SetPreview(FImageUtils::ImportBufferAsTexture2D(Slot.Thumbnail));
		}
	}
	const int32 Pages = (UAdventureSaveSubsystem::Count(Category)+5)/6;
	Text(Menu->Notes,FString::Printf(TEXT("第 %d / %d 页      %s %s     %s 删除已有存档"),Page+1,Pages,
		*KeyName(EAdventureKey::Accept), bSave ? TEXT("保存") : TEXT("读取"), *KeyName(EAdventureKey::Space)));
	if (bSave && Library->IsReplaying()) Text(Menu->Notes,TEXT("回放中 · 另存到空白槽位后将从此路线继续游戏"));
	if (Pages > 1)
	{
		Add(Menu->Footer,TEXT("上一页"),[this,Pages](){ Page=(Page+Pages-1)%Pages; Draw(); });
		Add(Menu->Footer,TEXT("下一页"),[this,Pages](){ Page=(Page+1)%Pages; Draw(); });
	}
}
