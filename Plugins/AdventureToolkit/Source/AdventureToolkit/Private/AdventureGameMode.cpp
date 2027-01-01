#include "AdventureGameMode.h"

#include "AdventureDialogueWidget.h"
#include "AdventureGameInstance.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "AdventureMenuWidget.h"
#include "Camera/CameraTypes.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "AdventureStorySubsystem.h"
#include "AdventureCampaign.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "GameFramework/PlayerInput.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "SceneView.h"

void UAdventureLocalPlayer::GetViewPoint(FMinimalViewInfo& OutViewInfo) const
{
	Super::GetViewPoint(OutViewInfo);
	const auto* Library = UGameInstance::GetSubsystem<UAdventureSaveSubsystem>(GetGameInstance());
	if (!Library) return;
	// Constrain the final scene projection after camera cuts. UMG keeps the whole viewport.
	OutViewInfo.bConstrainAspectRatio = true;
	OutViewInfo.AspectRatio = Library->Settings.GetSceneAspectRatio();
	OutViewInfo.AsymmetricCropFraction = FVector4f::One();
}

bool UAdventureLocalPlayer::GetProjectionData(FViewport* Viewport, FSceneViewProjectionData& ProjectionData, int32 StereoViewIndex) const
{
	if (!Super::GetProjectionData(Viewport,ProjectionData,StereoViewIndex)) return false;
	const FIntRect& View = ProjectionData.GetViewRect();
	if (StereoViewIndex != INDEX_NONE || View != ProjectionData.GetConstrainedViewRect()) return true;

	// FViewport skips the bars for aspect differences <= 0.01. Fit those last few pixels too.
	const auto* Library = UGameInstance::GetSubsystem<UAdventureSaveSubsystem>(GetGameInstance());
	if (!Library || View.IsEmpty()) return true;
	const float Ratio = Library->Settings.GetSceneAspectRatio();
	const FIntPoint FrameSize(FMath::Clamp(FMath::RoundToInt(View.Height()*Ratio),1,View.Width()),
		FMath::Clamp(FMath::RoundToInt(View.Width()/Ratio),1,View.Height()));
	const FIntPoint Min = View.Min + (View.Size()-FrameSize)/2;
	ProjectionData.SetConstrainedViewRectangle(FIntRect(Min,Min+FrameSize));
	return true;
}

AAdventureGameMode::AAdventureGameMode()
{
	PlayerControllerClass = AAdventurePlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}

AAdventurePlayerController::AAdventurePlayerController()
{
	bShowMouseCursor = true;
}

void AAdventurePlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) return;
	Library = GetGameInstance()->GetSubsystem<UAdventureSaveSubsystem>();
	if (!Library || !MenuClass || !Library->Chapter)
	{
		UE_LOG(LogTemp, Warning,TEXT("Adventure: configure the Game Instance, Chapter and MenuClass on your Blueprints."));
		return;
	}
	const auto* Game = Library->Game.Get();
	const FString Map = UGameplayStatics::GetCurrentLevelName(this,true);
	const bool bTitle = Map == Game->TitleMap.ToSoftObjectPath().GetAssetName();
	if (!bTitle && Map != Game->StoryMap.ToSoftObjectPath().GetAssetName())
	{
		bool bStoryMap = false;
		if (Game->Campaign)
			for (const auto& Entry : Game->Campaign->Chapters)
				for (const auto& Scene : Entry.Scenes)
					if (Scene && Scene->Map.ToSoftObjectPath().GetAssetName() == Map) bStoryMap = true;
		if (!bStoryMap) return;
	}

	Library->OnSettingsApplied.AddUniqueDynamic(this,&AAdventurePlayerController::BindKeys);
	Library->OnSaved.AddUniqueDynamic(this,&AAdventurePlayerController::Saved);
	Library->Mix(Library->Settings);
	Menu = CreateWidget<UAdventureMenuWidget>(this, MenuClass);
	if (!ensure(Menu && Menu->ControlClass)) return;
	Menu->AddToViewport(MenuZOrder);
	SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
	BindKeys();
	if (bTitle)
	{
		Library->SelectChapter(Library->Journey->FirstChapter());
		Open(Library->ApplyRendererFallback() ? EAdventureScreen::Restart : EAdventureScreen::Title);
		return;
	}

	Story = Library->Journey->Bind(this);
	if (!Story)
	{
		Library->Notice = TEXT("章节或存档镜头无效，无法载入");
		Library->Journey->Title();
		return;
	}
	Story->OnHistoryRequested.AddUniqueDynamic(this,&AAdventurePlayerController::History);
	Story->OnFinished.AddUniqueDynamic(this,&AAdventurePlayerController::EndStory);
	Open(EAdventureScreen::Play);
}

void AAdventurePlayerController::EndPlay(EEndPlayReason::Type Reason)
{
	if (Library)
	{
		Library->OnSettingsApplied.RemoveDynamic(this,&AAdventurePlayerController::BindKeys);
		Library->OnSaved.RemoveDynamic(this,&AAdventurePlayerController::Saved);
		Library->StopPreview();
	}
	if (Mapping && GetLocalPlayer())
	{
		if (auto* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			Input->RemoveMappingContext(Mapping);
	}
	Super::EndPlay(Reason);
}

void AAdventurePlayerController::BindKeys()
{
	auto* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	auto* Enhanced = CastChecked<UEnhancedInputComponent>(InputComponent);
	if (Mapping) Input->RemoveMappingContext(Mapping);
	Mapping = NewObject<UInputMappingContext>(this);
	const auto& Keys = Library->Settings.Keys;
	for (int32 I = 0; I < Keys.Num(); ++I)
	{
		if (!Actions.IsValidIndex(I))
		{
			auto* Action = NewObject<UInputAction>(this);
			Actions.Add(Action);
			Action->ValueType = EInputActionValueType::Boolean;
			Enhanced->BindAction(Action,ETriggerEvent::Started,this,&AAdventurePlayerController::Press,EAdventureKey(I));
			if (EAdventureKey(I) == EAdventureKey::Hold || EAdventureKey(I) == EAdventureKey::RightHold)
				Enhanced->BindAction(Action,ETriggerEvent::Completed,this,&AAdventurePlayerController::ReleaseHold);
		}
		Mapping->MapKey(Actions[I],Keys[I]);
	}
#if !UE_BUILD_SHIPPING
	PlayerInput->DebugExecBindings.RemoveAll([&](const FKeyBind& Bind) { return Keys.Contains(Bind.Key); });
#endif
	Input->AddMappingContext(Mapping,100);
}

bool AAdventurePlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	if (Listening != INDEX_NONE && Params.Event == IE_Pressed)
	{
		const int32 Index = Listening;
		Listening = INDEX_NONE;
		if (!Draft.Rebind(Index,Params.Key)) Toast(TEXT("按键已占用或不可用"));
		Draw(true);
		return true;
	}
	if (Menu && Params.Key == EKeys::Enter && Params.Event == IE_Pressed &&
		(IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt)))
	{
		ToggleFullscreen();
		return true;
	}
	return Super::InputKey(Params);
}

void AAdventurePlayerController::ToggleFullscreen()
{
	if (IsSettingUp() || Screen == EAdventureScreen::Restart) return;
	if (Screen == EAdventureScreen::Video || Screen == EAdventureScreen::Prompt || Screen == EAdventureScreen::Settings) return;
	FAdventureSettings Values = Library->Settings;
	Values.ReadVideo();
	Values.Mode = Values.Mode == 2 ? 1 : 2;
	if (Library->ApplySettings(Values))
	{
		PreviewReturn = Screen;
		Open(EAdventureScreen::Video);
	}
}

void AAdventurePlayerController::ReturnFromPreview()
{
	const auto Target = PreviewReturn.Get(Origin);
	PreviewReturn.Reset();
	Open(Target);
}

void AAdventurePlayerController::Press(EAdventureKey Key)
{
	if (!Menu || bReturnAfterSave || Listening != INDEX_NONE) return;
	if (Key == EAdventureKey::Fullscreen) { ToggleFullscreen(); return; }
	if (bHidden) { HideUI(); return; }
	if (Key == EAdventureKey::Back || Key == EAdventureKey::Cancel) { Back(); return; }
	if (Screen != EAdventureScreen::Play)
	{
		switch (Key)
		{
		case EAdventureKey::Up: Navigate(-1); break;
		case EAdventureKey::Down: Navigate(1); break;
		case EAdventureKey::Space:
			if (Items.IsValidIndex(Selected)) Items[Selected]->AltClick();
			break;
		case EAdventureKey::Accept:
			if (Items.IsValidIndex(Selected)) Items[Selected]->Click();
			break;
		case EAdventureKey::Left:
		case EAdventureKey::Right:
		{
			const int32 Direction = Key == EAdventureKey::Left ? -1 : 1;
			if (Screen == EAdventureScreen::Settings && Tab != 3 && Items.IsValidIndex(Selected) && Items[Selected]->GetParent() == Menu->Rows)
				Items[Selected]->Action(Direction);
			else Navigate(Direction, true);
			break;
		}
		default: break;
		}
		return;
	}
	if (!Story || !Story->GetPanel()) return;
	switch (Key)
	{
	case EAdventureKey::Up: Story->GetPanel()->NavigateChoice(-1); break;
	case EAdventureKey::Down: Story->GetPanel()->NavigateChoice(1); break;
	case EAdventureKey::Accept: Story->GetPanel()->AcceptChoice(); break;
	case EAdventureKey::Click:
	case EAdventureKey::Space: Story->Advance(); break;
	case EAdventureKey::Wheel:
	case EAdventureKey::History: History(); break;
	case EAdventureKey::Auto:
		bSkip = bHold = false;
		Story->SetAutoRead(!Story->bAutoRead);
		break;
	case EAdventureKey::Hold:
	case EAdventureKey::RightHold:
		bHold = true;
		Story->SetFastForward(true);
		break;
	case EAdventureKey::Skip:
		bSkip = !Story->bFastForward;
		Story->SetFastForward(bSkip);
		if (!Story->bFastForward && bSkip) Toast(TEXT("仅快进已读内容，遇到选项时暂停"));
		bSkip = Story->bFastForward;
		break;
	case EAdventureKey::Hide:
	case EAdventureKey::Middle: HideUI(); break;
	case EAdventureKey::QuickSave:
		if (Library->IsReplaying()) Toast(TEXT("回放中，请另存到空白手动槽位"));
		else if (!Library->SaveSlot(EAdventureRecordType::Quick)) Toast(TEXT("快速保存失败"));
		break;
	case EAdventureKey::QuickLoad:
		if (!Library->LoadSlot(EAdventureRecordType::Quick,Library->Latest(EAdventureRecordType::Quick)))
			Toast(Library->IsSaving() ? TEXT("正在保存，请稍候") : TEXT("没有可读取的快速存档"));
		break;
	case EAdventureKey::Save: Open(EAdventureScreen::Save); break;
	case EAdventureKey::Load: Open(EAdventureScreen::Load); break;
	case EAdventureKey::Routes: Open(EAdventureScreen::Routes); break;
	default:
		if (Key >= EAdventureKey::One) Story->Choose(int32(Key) - int32(EAdventureKey::One));
		break;
	}
}

void AAdventurePlayerController::ReleaseHold()
{
	if (Story && bHold) Story->SetFastForward(bSkip);
	bHold = false;
}

void AAdventurePlayerController::HideUI()
{
	bHidden = !bHidden;
	Menu->SetVisibility(bHidden ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	Story->GetPanel()->SetVisibility(Menu->GetVisibility());
	SetShowMouseCursor(!bHidden);
}

void AAdventurePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!Menu) return;
	// Losing focus or rebuilding a pressed button cancels the pending click.
	const bool bCaptured = FSlateApplication::Get().HasAnyMouseCaptor();
	if (!bCaptured)
	{
		const auto* Panel = Story ? Story->GetPanel() : nullptr;
		if (Menu->HasUserFocusedDescendants(this) || (Panel && Panel->HasUserFocusedDescendants(this)))
			UWidgetBlueprintLibrary::SetFocusToGameViewport();
		if (bRefreshSlots) Draw(true);
		if (Screen == EAdventureScreen::Save || Screen == EAdventureScreen::Load) Menu->FitCards();
	}
	if (!Library->Notice.IsEmpty())
	{
		Toast(Library->Notice);
		Library->Notice.Reset();
	}
	if (HideNoticeAt && FPlatformTime::Seconds() >= HideNoticeAt)
	{
		HideNoticeAt = 0;
		Menu->Banner->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Screen == EAdventureScreen::Video)
	{
		const int32 Time = Library->SecondsLeft();
		if (!Time)
		{
			Library->ConfirmDisplay(false);
			ReturnFromPreview();
		}
		else Menu->Kicker->SetText(FText::FromString(FString::Printf(TEXT("将在 %d 秒后恢复"),Time)));
	}
	if (Screen == EAdventureScreen::Play && (bLastAuto != Story->bAutoRead || bLastSkip != Story->bFastForward))
	{
		if (!Story->bFastForward) bSkip = false;
		if (!bCaptured) DrawBar();
	}
}

void AAdventurePlayerController::History()
{
	Open(EAdventureScreen::History);
}

void AAdventurePlayerController::EndStory()
{
	Library->Journey->Finish(Story->GetCompletedState());
}

void AAdventurePlayerController::ReturnToTitle()
{
	if (Library->IsReplaying()) { Library->Journey->Title(); return; }
	bReturnAfterSave = Library->SaveSlot(EAdventureRecordType::Auto);
	if (!bReturnAfterSave) Toast(TEXT("未能自动保存"));
	else Toast(TEXT("正在保存…"));
}

void AAdventurePlayerController::Saved(EAdventureRecordType Type,int32 Index,bool bSuccess)
{
	if (bReturnAfterSave && !Library->IsSaving())
	{
		bReturnAfterSave = false;
		if (bSuccess) { Library->Journey->Title(); return; }
	}
	if (!bSuccess) Toast(TEXT("保存失败，请检查磁盘空间"));
	else if (Type == EAdventureRecordType::Quick) Toast(FString::Printf(TEXT("已快速保存  ·  %02d"),Index+1));
	else if (Type == EAdventureRecordType::Manual) Toast(TEXT("已保存"));
	if ((Screen == EAdventureScreen::Save || Screen == EAdventureScreen::Load) && Category == Type)
		bRefreshSlots = true;
}
