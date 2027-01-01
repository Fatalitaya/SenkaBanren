#include "AdventureMenuWidget.h"
#include "AdventureGameMode.h"
#include "AdventureDialogueWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Kismet/KismetSystemLibrary.h"

void UAdventureControlWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (Label) NormalTextColor = Label->GetColorAndOpacity();
	if (Select) NormalButtonTint = Select->GetBackgroundColor();
}

void UAdventureControlWidget::StyleSelection_Implementation(bool bSelected)
{
	Label->SetColorAndOpacity(bSelected ? FocusedTextColor : NormalTextColor);
	Select->SetBackgroundColor(bSelected ? FocusedButtonTint : NormalButtonTint);
}

FText UAdventureMenuWidget::FormatLabel_Implementation(const FText& Caption) const
{
	return Caption;
}

void UAdventureControlWidget::Click() { if(Action) Action(0); }
void UAdventureControlWidget::AltClick() { if(Extra) Extra(); }
void UAdventureControlWidget::Changed(float Value) { if(Adjust) Adjust(Value); }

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
	if (Box == Menu->QuickBar && Menu->QuickControlClass) Class = Menu->QuickControlClass;
	if (Box == Menu->Rows && Menu->RowClass) Class = Menu->RowClass;
	if (Box == Menu->Cards && Menu->SaveCardClass) Class = Menu->SaveCardClass;
	auto* Row = CreateWidget<UAdventureControlWidget>(this,Class);
	Row->Label->SetText(Menu->FormatLabel(FText::FromString(Label)));
	Text(Row->Detail,Description);
	Show(Row->Detail,!Description.IsEmpty());
	Show(Row->Preview,false);
	Show(Row->Volume,false);
	Show(Row->Secondary,false);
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
		const int32 Columns = FMath::Max(1,Menu->SaveColumns);
		auto* Cell = Menu->Cards->AddChildToUniformGrid(Row,I/Columns,I%Columns);
		Cell->SetHorizontalAlignment(HAlign_Fill);
		Cell->SetVerticalAlignment(VAlign_Fill);
		if (auto* Slot = Cast<UHorizontalBoxSlot>(Row->Select->Slot)) Slot->SetVerticalAlignment(VAlign_Fill);
	}
	else Box->AddChild(Row);
	return Row;
}

void AAdventurePlayerController::Secondary(UAdventureControlWidget* Row,const FString& Label,TFunction<void()> Action)
{
	Row->Extra = MoveTemp(Action);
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

void AAdventurePlayerController::Navigate(int32 Direction)
{
	if (Screen == EAdventureScreen::History)
	{
		Menu->Scroll->SetScrollOffset(Menu->Scroll->GetScrollOffset() + Direction*100);
		return;
	}
	if (Items.IsEmpty()) return;
	Selected = (Selected + Direction + Items.Num()) % Items.Num();
	Highlight();
	const auto* Parent = Items[Selected]->GetParent();
	if (Parent == Menu->Rows || Parent == Menu->Cards) Menu->Scroll->ScrollWidgetIntoView(Items[Selected]);
}

void AAdventurePlayerController::Toast(const FString& Message)
{
	Text(Menu->Message,Message);
	// Notifications can overlap the toolbar. Their text must also ignore hit tests.
	Menu->Banner->SetVisibility(ESlateVisibility::HitTestInvisible);
	HideNoticeAt = FPlatformTime::Seconds()+2;
}

void AAdventurePlayerController::Open(EAdventureScreen Target)
{
	if (Target == EAdventureScreen::Settings)
	{
		Draft = Library->Settings;
		Draft.ReadVideo();
		Resolutions.Reset();
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
		Resolutions.AddUnique(Draft.Resolution);
		Tab = 0;
	}
	if (Target == EAdventureScreen::Save || Target == EAdventureScreen::Load)
	{
		Category = EAdventureRecordType::Manual;
		Page = 0;
	}
	if (Screen == EAdventureScreen::Play || Screen == EAdventureScreen::Pause || Screen == EAdventureScreen::Title) Origin = Screen;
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
	Previous = Screen;
	Prompt = Question;
	Proceed = MoveTemp(Action);
	Screen = EAdventureScreen::Prompt;
	Draw();
}

void AAdventurePlayerController::Confirm()
{
	auto Response = MoveTemp(Proceed);
	Screen = Previous;
	Draw();
	if (Response) Response();
}

void AAdventurePlayerController::Back()
{
	if (bReturnAfterSave) return;
	switch (Screen)
	{
	case EAdventureScreen::Title: return;
	case EAdventureScreen::Play: Open(EAdventureScreen::Pause); return;
	case EAdventureScreen::Pause: Open(EAdventureScreen::Play); return;
	case EAdventureScreen::Prompt:
		Proceed = nullptr;
		Screen = Previous;
		Draw();
		return;
	case EAdventureScreen::Video: Library->ConfirmDisplay(false); break;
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
	const bool bHome = Screen == EAdventureScreen::Title || Screen == EAdventureScreen::Pause || Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Video;
	Show(Menu->Poster,!Story);
	Show(Menu->Shade,!bPlay);
	Show(Menu->Home,bHome);
	Show(Menu->Page,!bHome && !bPlay);
	Show(Menu->QuickBar,bPlay);
	Menu->Banner->SetVisibility(HideNoticeAt > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	Text(Menu->Notes,TEXT(""));
	if (!bKeepFocus)
	{
		Selected = 0;
		Menu->Scroll->ScrollToStart();
	}
	if (bPlay) DrawBar();
	else if (bHome) DrawHome();
	else
	{
		if (Screen == EAdventureScreen::Settings) DrawSettings();
		else if (Screen == EAdventureScreen::Save || Screen == EAdventureScreen::Load) DrawSlots();
		else if (Screen == EAdventureScreen::Routes) DrawRoutes();
		else
		{
			Text(Menu->Heading,TEXT("历史记录"));
			const auto& Log = Story->GetState().History;
			for (int32 I=Log.Num()-1; I>=0; --I)
			{
				auto* Entry = Add(Menu->Rows,Log[I],nullptr);
				Entry->Select->SetIsEnabled(true);
				Entry->Select->SetVisibility(ESlateVisibility::HitTestInvisible);
				Entry->Label->SetAutoWrapText(true);
			}
		}
		Add(Menu->Footer,Screen == EAdventureScreen::Settings ? TEXT("取消") : TEXT("返回"),[this](){ Back(); });
	}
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
	if (Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Video)
	{
		const bool bVideo = Screen == EAdventureScreen::Video;
		Text(Menu->Title,bVideo ? TEXT("保留设置？") : Prompt);
		Menu->Title->SetAutoWrapText(true);
		Add(Box,TEXT("取消"),Cancel);
		Add(Box,TEXT("确认"),[this,bVideo]()
		{
			if (bVideo)
			{
				Library->ConfirmDisplay(true);
				Open(Origin);
			}
			else Confirm();
		});
		return;
	}
	if (Screen == EAdventureScreen::Title)
	{
		TFunction<void()> Continue;
		if (Library->MostRecent().Valid()) Continue = [this]()
		{
			if (!Library->ContinueGame()) { Toast(TEXT("未找到有效存档")); Draw(); }
		};
		Add(Box,TEXT("继续游戏"),MoveTemp(Continue));
		Add(Box,TEXT("开始游戏"),[this](){ Library->NewGame(); });
	}
	else
	{
		Text(Menu->Title,TEXT("暂停"));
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
		Add(Menu->QuickBar,Label,[this,Key](){ Press(Key); });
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
			const FString Prefix = int32(Category) == I ? TEXT("●  ") : TEXT("");
			Add(Menu->Tabs,Prefix+Names[I],[this,I](){ Category = EAdventureRecordType(I); Page=0; Draw(); });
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
		if (bSave) Action = [this,I]()
		{
			auto Save = [this,I]()
			{
				if (!Library->SaveSlot(Category,I,true)) Toast(TEXT("正在保存，请稍候"));
			};
			if (Library->Find(Category,I)->bExists) Ask(TEXT("覆盖存档？"),Save);
			else Save();
		};
		else if (Slot.Valid()) Action = [this,I]()
		{
			if (!Library->LoadSlot(Category,I)) { Toast(TEXT("暂时无法读取此存档")); Draw(true); }
		};
		auto* Row = Add(Menu->Cards,Label,MoveTemp(Action),Details);
		Row->Label->SetAutoWrapText(true);
		if (Slot.bExists)
		{
			Secondary(Row,TEXT("删除"),[this,I]()
			{
				Ask(TEXT("删除存档？"),[this,I]()
				{
					if (!Library->DeleteSlot(Category,I)) Toast(TEXT("删除失败"));
					Draw();
				});
			});
		}
		if (!Slot.Thumbnail.IsEmpty())
		{
			Row->Preview->SetBrushFromTexture(FImageUtils::ImportBufferAsTexture2D(Slot.Thumbnail));
			Show(Row->Preview,true);
		}
	}
	const int32 Pages = (UAdventureSaveSubsystem::Count(Category)+5)/6;
	Text(Menu->Notes,FString::Printf(TEXT("第 %d / %d 页"),Page+1,Pages));
	if (Pages > 1)
	{
		Add(Menu->Footer,TEXT("上一页"),[this,Pages](){ Page=(Page+Pages-1)%Pages; Draw(); });
		Add(Menu->Footer,TEXT("下一页"),[this,Pages](){ Page=(Page+1)%Pages; Draw(); });
	}
}

void AAdventurePlayerController::DrawRoutes()
{
	const auto* Book = Library->Chapter.Get();
	Text(Menu->Heading,FString(TEXT("剧情路线    /    ")) + Book->Title.ToString());
	int32 Endings = 0;
	for (const auto& Pair : Book->Beats) if (Pair.Value.IsEnding()) ++Endings;
	const auto* Profile = Library->Progress.Get();
	Text(Menu->Notes,FString::Printf(TEXT("已解锁结局  %d / %d      选择已解锁的关键节点，可从当时的状态重新开始。"),Profile->Endings.Num(),Endings));
	TSet<FName> Visited;
	TFunction<void(FName,FString)> Walk = [&](FName Id,FString Indent)
	{
		while (!Id.IsNone() && !Visited.Contains(Id))
		{
			Visited.Add(Id);
			const auto& Beat = Book->Beats.FindChecked(Id);
			const bool bCurrent = Story && Story->CurrentBeat == Id;
			const bool bSeen = Profile->Seen.Contains(Id);
			const bool bOpen = Profile->Routes.Contains(Id);
			if (bCurrent || Beat.IsKey() || Id == Book->Entry)
			{
				FString Label = Indent;
				if (bCurrent) Label += TEXT("▶  当前    ");
				if (Beat.IsEnding()) Label += TEXT("结局    ");
				else if (!Beat.Choices.IsEmpty()) Label += TEXT("分歧    ");
				else if (Beat.bCheckpoint) Label += TEXT("检查点    ");
				Label += bSeen ? (Beat.RouteTitle.IsEmpty() ? Beat.Line.ToString() : Beat.RouteTitle.ToString()) : TEXT("未探索");
				TFunction<void()> Replay;
				if (bOpen) Replay = [this,Id]()
				{
					Ask(TEXT("从此处重玩？"),[this,Id](){ if (!Library->Replay(Id)) Toast(TEXT("无法恢复该节点")); });
				};
				Add(Menu->Rows,Label,MoveTemp(Replay));
			}
			for (int32 I=0; I<Beat.Choices.Num(); ++I)
			{
				const auto& Choice = Beat.Choices[I];
				const FString Path = FString::Printf(TEXT("    %d    /    "),I+1);
				Walk(Choice.Target, Indent + Path + (Profile->Seen.Contains(Choice.Target) ? Choice.Label.ToString() : TEXT("？？？")) + TEXT("    →    "));
			}
			for (const auto& Branch : Beat.Branches) Walk(Branch.Target,Indent+TEXT("    →    "));
			Id = Beat.Next;
		}
	};
	Walk(Book->Entry,FString());
}
