#if WITH_DEV_AUTOMATION_TESTS

#include "AdventureGameMode.h"
#include "AdventureGameInstance.h"
#include "AdventureMenuWidget.h"
#include "AdventureDialogueWidget.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelWidget.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "MoviePlayer.h"
#include "UnrealClient.h"
#include "InputKeyEventArgs.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureLoadingTest, "Plugins.AdventureToolkit.Loading",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureLoadingTest::RunTest(const FString& Parameters)
{
	auto* Game = NewObject<UAdventureGameInstance>(GEngine);
	TestFalse(TEXT("Idle before loading"), Game->IsLoading());
	Game->BeginLoading();
	Game->BeginLoading();
	TestTrue(TEXT("Manual loading without a viewport"), Game->IsLoading());
	Game->EndLoading();
	TestFalse(TEXT("Repeated entry opens only once"), Game->IsLoading());
	Game->EndLoading();
	TestFalse(TEXT("Repeated exit stays idle"), Game->IsLoading());
	return true;
}

// Run with -game and a threaded renderer. This deliberately blocks only the test's game thread.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureLoadingThreadTest, "Adventure.LoadingThread",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAdventureLoadingThreadTest::RunTest(const FString& Parameters)
{
	auto* View = GEngine->GameViewport.Get();
	auto* Game = View ? Cast<UAdventureGameInstance>(View->GetGameInstance()) : nullptr;
	if (!Game || !IsMoviePlayerEnabled() || !FApp::CanEverRender())
	{
		AddInfo(TEXT("Requires an AdventureGameInstance in standalone mode with threaded rendering."));
		return true;
	}

	std::atomic<int32> Frames{0};
	auto& Rendered = FSlateApplication::Get().GetRenderer()->OnSlateWindowRendered();
	const auto Handle = Rendered.AddLambda([&Frames](SWindow&)
	{
		if (IsInSlateThread()) ++Frames;
	});
	Game->BeginLoading();
	TestTrue(TEXT("Threaded screen started"), GetMoviePlayer()->IsMovieCurrentlyPlaying());
	FPlatformProcess::SleepNoStats(.5f);
	const int32 Draws = Frames.load();
	Game->EndLoading();
	Rendered.Remove(Handle);
	AddInfo(FString::Printf(TEXT("Slate loading thread drew %d frames while the game thread was blocked"), Draws));
	TestTrue(TEXT("Slate continued drawing"), Draws > 1);
	TestFalse(TEXT("Returned to the game viewport"), GetMoviePlayer()->IsMovieCurrentlyPlaying());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureSettingsTest, "Plugins.AdventureToolkit.SettingsAndInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureSettingsTest::RunTest(const FString& Parameters)
{
	FAdventureSettings Values;
	TestTrue(TEXT("Default settings"),Values.IsValid());
	TestFalse(TEXT("Conflict"),Values.Rebind(int32(EAdventureKey::Auto),EKeys::Tab));
	TestTrue(TEXT("New shortcut"),Values.Rebind(int32(EAdventureKey::Auto),EKeys::B));
	Values.Muted[3] = true;
	auto* User = NewObject<UAdventurePreferences>();
	User->Settings = Values;
	TArray<uint8> Buffer;
	TestTrue(TEXT("Serialize settings"),UGameplayStatics::SaveGameToMemory(User,Buffer));
	const auto* Restored = Cast<UAdventurePreferences>(UGameplayStatics::LoadGameFromMemory(Buffer));
	if (!TestNotNull(TEXT("Load settings"),Restored)) return false;
	TestTrue(TEXT("Persistent shortcut"),Restored->Settings.Keys[int32(EAdventureKey::Auto)] == EKeys::B);
	TestTrue(TEXT("Persist muted SFX"),Restored->Settings.Muted[3]);
	TestEqual(TEXT("Reset defaults"),FAdventureSettings().Speed,30);
	TestEqual(TEXT("Manual slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Manual),60);
	TestEqual(TEXT("Quick slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Quick),3);
	TestEqual(TEXT("Auto slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Auto),10);
	return true;
}

// Run in standalone -game twice with the same temporary -UserDir (see README).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureJourneyTest, "Adventure.Journey",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

class FAdventureJourney : public IAutomationLatentCommand
{
	FAdventureJourneyTest* Test;
	int32 Step = 0;
	double After = 0;
	double Limit = FPlatformTime::Seconds()+90;
	FKey Held;
	TOptional<FVector2f> MouseDown;
	int32 OriginalSpeed = 0;
	FAdventureState Checkpoint;
	FName Fork;
	FName FirstEnding;
	bool bRestart;
	bool bCaptured = false;
	FDelegateHandle LoadCheck;
	bool bSawMapLoad = false;

	UWidget* ChoiceButton(UAdventureDialogueWidget* Panel, int32 Index)
	{
		auto* Choices = Cast<UPanelWidget>(Panel->GetWidgetFromName(TEXT("ChoicesPanel")));
		auto* Choice = Choices ? Cast<UAdventureChoiceWidget>(Choices->GetChildAt(Index)) : nullptr;
		return Choice ? Choice->GetWidgetFromName(TEXT("ChoiceButton")) : nullptr;
	}

	FWidgetPath MovePointer(UGameViewportClient* View, FVector2f Pos, const TSet<FKey>& Buttons = {})
	{
		auto& Slate = FSlateApplication::Get();
		const FWidgetPath Path = Slate.LocateWindowUnderMouse(Pos, {View->GetWindow().ToSharedRef()});
		const FPointerEvent Move(Slate.CursorPointerIndex, Pos, Slate.GetCursorPos(), Buttons, EKeys::Invalid, 0, {});
		Slate.RoutePointerMoveEvent(Path, Move, false);
		return Path;
	}

	// Release at the original screen position even if an asynchronous refresh changed the layout.
	void Mouse(UGameViewportClient* View, UWidget* Target, EInputEvent Input)
	{
		const bool bDown = Input == IE_Pressed;
		if (bDown && !Test->TestNotNull(TEXT("Mouse target"),Target)) return;
		if (!bDown && !MouseDown.IsSet()) return;
		auto& Slate = FSlateApplication::Get();
		const FVector2f Pos = Target ? Target->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(.5f, .5f)) : MouseDown.GetValue();
		const TSet<FKey> HeldButtons{EKeys::LeftMouseButton};
		const TSet<FKey> NoButtons;
		const FWidgetPath Path = MovePointer(View,Pos,bDown ? NoButtons : HeldButtons);
		if (Target && !Test->TestTrue(*FString::Printf(TEXT("Hit test at step %d"),Step-1), Path.ContainsWidget(Target->GetCachedWidget().Get()))) return;
		if (bDown) MouseDown = Pos;
		else MouseDown.Reset();
		const FPointerEvent Event(Slate.CursorPointerIndex, Pos, Pos, bDown ? HeldButtons : NoButtons, EKeys::LeftMouseButton, 0, {});
		const FReply Reply = bDown ? Slate.RoutePointerDownEvent(Path, Event) : Slate.RoutePointerUpEvent(Path, Event);
		Test->TestTrue(*FString::Printf(TEXT("Mouse input handled near step %d"),Step-1), Reply.IsEventHandled());
	}

	void Shot(const FString& Label)
	{
		FScreenshotRequest::RequestScreenshot(Label+TEXT(".png"),true,false);
	}

public:
	FAdventureJourney(FAdventureJourneyTest* InTest,bool bResume) : Test(InTest), bRestart(bResume) {}
	~FAdventureJourney() override { FCoreUObjectDelegates::PreLoadMap.Remove(LoadCheck); }

	virtual bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Limit)
		{
			Test->AddError(FString::Printf(TEXT("Timed out at step %d"),Step));
			return true;
		}
		if (Now < After) return false;
		auto* View = GEngine->GameViewport.Get();
		auto* PC = View ? Cast<AAdventurePlayerController>(View->GetWorld()->GetFirstPlayerController()) : nullptr;
		if (!PC || !PC->Library || !PC->Menu) return false;
		auto* Library = PC->Library.Get();
		auto* Story = PC->Story.Get();
		auto* Menu = PC->Menu.Get();
		const auto* Book = Library->Chapter.Get();
		if (Step == 0)
		{
			for (const auto& Pair : Book->Beats)
			{
				if (Pair.Value.Choices.Num() >= 2)
				{
					Fork = Pair.Key;
					break;
				}
			}
			if (!Test->TestFalse(TEXT("Fixture contains a fork"),Fork.IsNone())) return true;
		}
		const auto& Choices = Book->Beats.FindChecked(Fork).Choices;
		const FName CheckpointId = Book->Beats.FindChecked(Choices[0].Target).Next;
		auto Send = [&](FKey Key,EInputEvent Event)
		{
			PC->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),Key,Event,FPlatformTime::Cycles64()));
		};
		if (Held.IsValid())
		{
			Send(Held,IE_Released);
			Held = FKey();
			return false;
		}
		if (Library->IsSaving()) return false;
		if (MouseDown.IsSet())
		{
			Mouse(View,nullptr,IE_Released);
			return false;
		}
		auto Click = [&](UWidget* Target){ Mouse(View,Target,IE_Pressed); };
		auto Control = [](UPanelWidget* Box,int32 Index){ return CastChecked<UAdventureControlWidget>(Box->GetChildAt(Index)); };
		auto Tap = [&](FKey Key){ Held = Key; Send(Key,IE_Pressed); };
		auto FinishLine = [&](){ if (!Story->bLineComplete) Story->Advance(); };
		auto Advance = [&](){ FinishLine(); Story->Advance(); };
		After = Now+.12;
		if (((Step>=1 && Step<=11) || (Step>=13 && Step<=16) || (Step>=21 && Step<=24)) && !Story)
		{
			Test->AddError(FString::Printf(TEXT("Demo did not start at step %d"),Step));
			return true;
		}
		// Keep each screen visible through the render that services the screenshot.
		if (!bCaptured && (Step==0 || Step==5 || Step==10 || Step==18))
		{
			bCaptured=true;
			Shot(Step==0 ? TEXT("Title") : Step==5 ? TEXT("Choice") : Step==10 ? TEXT("Checkpoint") : TEXT("Video"));
			return false;
		}
		bCaptured=false;
		switch (Step++)
		{
		case 0:
			if (!Test->TestTrue(TEXT("Title"),PC->Screen == EAdventureScreen::Title)) return true;
			Test->TestFalse(TEXT("Title finished loading"), Library->Game->IsLoading());
			// PreLoadMap follows PreLoadMapWithContext and runs before synchronous loading.
			LoadCheck = FCoreUObjectDelegates::PreLoadMap.AddWeakLambda(Library, [this, Library](const FString&)
			{
				auto* Game = Library->Game.Get();
				bSawMapLoad = true;
				Game->EndLoading();
				Test->TestTrue(TEXT("Automatic loading survives a manual exit"), Game->IsLoading());
				if (IsMoviePlayerEnabled())
					Test->TestTrue(TEXT("Map travel uses threaded Slate"), GetMoviePlayer()->IsMovieCurrentlyPlaying());
				if (!bRestart) Game->BeginLoading();
			});
			if (bRestart)
			{
				const auto* Slot = Library->Find(EAdventureRecordType::Manual,0);
				if (!Test->TestTrue(TEXT("Valid manual save"),Slot->Valid())) return true;
				Checkpoint = Slot->State;
				Test->TestTrue(TEXT("Thumbnail"),Slot->Thumbnail.Num()>100);
				Test->TestTrue(TEXT("Persistent key"),Library->Settings.Keys[int32(EAdventureKey::Auto)] == EKeys::B);
				Test->TestEqual(TEXT("Persistent volume"),Library->Settings.Volumes[3],45);
				Test->TestTrue(TEXT("Continue across levels"),Library->ContinueGame());
				Step=10;
			}
			else
			{
				// Leave the first line unfinished while waiting for the initial autosave.
				OriginalSpeed = Library->Settings.Speed;
				Library->Settings.Speed = 5;
				Library->NewGame();
			}
			break;
		case 1:
			Test->TestTrue(TEXT("New game entered loading"), bSawMapLoad);
			Test->TestTrue(TEXT("Manual loading survives map exit"), Library->Game->IsLoading());
			Library->Game->EndLoading();
			Test->TestFalse(TEXT("Manual exit after first draw"), Library->Game->IsLoading());
			Test->TestEqual(TEXT("Chapter autosave"),Library->Latest(EAdventureRecordType::Auto),0);
			Test->TestFalse(TEXT("First line still typing"),Story->bLineComplete);
			Tap(EKeys::SpaceBar);
			break;
		case 2:
			Test->TestTrue(TEXT("First tap reveals"),Story->bLineComplete && Story->CurrentBeat == Book->Entry);
			Library->Settings.Speed = OriginalSpeed;
			Library->ApplyReading();
			Tap(EKeys::Enter);
			break;
		case 3:
			Test->TestEqual(TEXT("Single advance"),Story->CurrentBeat,Book->Beats.FindChecked(Book->Entry).Next);
			Story->SetFastForward(true);
			Test->TestFalse(TEXT("Unread stops skip"),Story->bFastForward);
			Click(Story->GetPanel()->GetWidgetFromName(TEXT("HistoryButton")));
			Step = 30;
			break;
		case 30:
			if (!Test->TestTrue(TEXT("History click"),PC->Screen==EAdventureScreen::History && Story->bReadingPaused)) return true;
			Click(Control(Menu->Footer,0)->Select);
			break;
		case 31:
			if (!Test->TestTrue(TEXT("Back from history"),PC->Screen==EAdventureScreen::Play && !Story->bReadingPaused)) return true;
			Tap(EKeys::A);
			Step = 4;
			break;
		case 4:
			Test->TestTrue(TEXT("Automatic reading enabled"),Story->bAutoRead);
			Story->ConfigureReading(0,.05f,true,1,.85f);
			After = Now+1;
			break;
		case 5:
			if (!Test->TestEqual(TEXT("Stops at choice"),Story->CurrentBeat,Fork)) return true;
			Test->TestFalse(TEXT("Auto paused"),Story->bAutoRead);
			Test->TestTrue(TEXT("Choice autosave"),Library->Latest(EAdventureRecordType::Auto)==1);
			Click(ChoiceButton(Story->GetPanel(),1));
			Mouse(View,ChoiceButton(Story->GetPanel(),0),IE_Released);
			if (!Test->TestEqual(TEXT("Dragging between choices cancels"),Story->CurrentBeat,Fork)) return true;
			Click(ChoiceButton(Story->GetPanel(),0));
			Test->TestEqual(TEXT("Wait for release"),Story->CurrentBeat,Fork);
			break;
		case 6:
			if (!Test->TestEqual(TEXT("First route"),Story->CurrentBeat,Choices[0].Target)) return true;
			Test->TestFalse(TEXT("Focus returned after click"),Story->GetPanel()->HasUserFocusedDescendants(PC));
			PC->Toast(TEXT("已快速保存  ·  01"));
			Click(Story->GetPanel()->GetWidgetFromName(TEXT("ContinueButton")));
			break;
		case 7:
		{
			if (!Test->TestEqual(TEXT("Continue click"),Story->CurrentBeat,CheckpointId)) return true;
			const FVector2f Pos = Menu->Message->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(.6f,.6f));
			const auto Path = FSlateApplication::Get().LocateWindowUnderMouse(Pos,{View->GetWindow().ToSharedRef()});
			Test->TestFalse(TEXT("Toast lets clicks through"),Path.ContainsWidget(Menu->Message->GetCachedWidget().Get()));
			Click(Control(Menu->QuickBar,8)->Select);
			// Changing the auto label must not replace a pressed toolbar button.
			Story->ConfigureReading(0,5,true,1,.85f);
			Story->SetAutoRead(true);
			After = Now+.8;
			break;
		}
		case 8:
			Story->SetAutoRead(false);
			if (!Test->TestTrue(TEXT("Menu click during auto change"),PC->Screen==EAdventureScreen::Pause)) return true;
			Test->TestTrue(TEXT("Menu pauses reading"),Story->bReadingPaused);
			Checkpoint = Story->ExportState();
			Test->TestTrue(TEXT("Checkpoint playing mid shot"),Checkpoint.Node==CheckpointId && Checkpoint.Frame>Book->Beats.FindRef(CheckpointId).SequenceFrame && Checkpoint.bPlaying);
			Test->TestEqual(TEXT("Checkpoint autosave"),Library->Latest(EAdventureRecordType::Auto),2);
			for (int32 I=0; I<4; ++I) Test->TestTrue(TEXT("Quick save"),Library->SaveSlot(EAdventureRecordType::Quick));
			break;
		case 9:
		{
			Test->TestEqual(TEXT("Pause freezes camera"),Story->ExportState().Frame,Checkpoint.Frame);
			Test->TestEqual(TEXT("Rotation"),Library->Latest(EAdventureRecordType::Quick),0);
			auto Values = Library->Settings;
			Values.Volumes[3] = 45;
			Values.Rebind(int32(EAdventureKey::Auto),EKeys::B);
			Values.Quality[1] = 2;
			Test->TestTrue(TEXT("Apply settings"),Library->ApplySettings(Values));
			Test->TestEqual(TEXT("Shadow quality"),UGameUserSettings::GetGameUserSettings()->GetShadowQuality(),2);
			Test->TestTrue(TEXT("Save"),Library->SaveSlot(EAdventureRecordType::Manual,0));
			Step = 21;
			break;
		}
		case 10:
		{
			Test->TestTrue(TEXT("Continue entered loading"), bSawMapLoad);
			Test->TestFalse(TEXT("Continue finished loading"), Library->Game->IsLoading());
			const auto State = Story->ExportState();
			Test->TestEqual(TEXT("Checkpoint recovered"),State.Node,Checkpoint.Node);
			Test->TestEqual(TEXT("History unchanged"),State.History.Num(),Checkpoint.History.Num());
			Test->TestTrue(TEXT("Restored frame and resumed"),State.bPlaying && State.Frame >= Checkpoint.Frame && State.Frame-Checkpoint.Frame<25);
			Test->AddInfo(FString::Printf(TEXT("Checkpoint saved %.3f, resumed %.3f"),Checkpoint.Frame,State.Frame));
			Test->TestTrue(TEXT("Variables restored"),State.Variables.OrderIndependentCompareEqual(Checkpoint.Variables));
			Test->TestEqual(TEXT("Restore skips autosave"),Library->Latest(EAdventureRecordType::Auto),2);
			Advance();
			break;
		}
		case 11:
			FirstEnding = Story->CurrentBeat;
			Test->TestTrue(TEXT("First ending"),Library->Progress->Endings.Contains(FirstEnding));
			Advance();
			break;
		case 12:
			if (!Test->TestTrue(TEXT("Back at title"),!Story)) return true;
			if (!Test->TestTrue(TEXT("Replay fork"),Library->Replay(Fork))) return true;
			break;
		case 13:
			Test->TestTrue(TEXT("Fork variables restored"),Story->GetState().Variables.OrderIndependentCompareEqual(Library->Progress->Routes.FindChecked(Fork).Variables));
			FinishLine();
			Tap(EKeys::Two);
			break;
		case 14:
			Test->TestEqual(TEXT("Second route"),Story->CurrentBeat,Choices[1].Target);
			Advance();
			Advance();
			FinishLine();
			Test->TestTrue(TEXT("Both endings"),FirstEnding != Story->CurrentBeat && Library->Progress->Endings.Contains(Story->CurrentBeat) && Library->Progress->Endings.Contains(FirstEnding));
			Tap(EKeys::M);
			break;
		case 15:
			Shot(TEXT("Routes"));
			break;
		case 16:
			Tap(EKeys::Escape);
			Step=38;
			break;
		case 38:
			if (!Test->TestTrue(TEXT("Escape returns from routes"),PC->Screen==EAdventureScreen::Play)) return true;
			PC->Open(EAdventureScreen::Pause);
			PC->ReturnToTitle();
			Step=17;
			break;
		case 17:
			Test->TestFalse(TEXT("Normal return"),Story!=nullptr);
			Test->TestEqual(TEXT("Return autosave"),Library->Latest(EAdventureRecordType::Auto),3);
			PC->Open(EAdventureScreen::Settings);
			Step=35;
			break;
		case 35:
			Click(Control(Menu->Rows,0)->Select);
			break;
		case 36:
			Test->TestEqual(TEXT("Click increments speed"),PC->Draft.Speed,Library->Settings.Speed+5);
			Click(Control(Menu->Rows,0)->Secondary);
			break;
		case 37:
			Test->TestEqual(TEXT("Minus restores speed"),PC->Draft.Speed,Library->Settings.Speed);
			Click(Control(Menu->Tabs,2)->Select);
			Step=25;
			break;
		case 25:
			if (!Test->TestEqual(TEXT("Audio tab click"),PC->Tab,2)) return true;
			Shot(TEXT("Sound"));
			Click(Control(Menu->Rows,0)->Volume);
			break;
		case 26:
			Test->TestEqual(TEXT("Volume slider"),PC->Draft.Volumes[0],50);
			Click(Control(Menu->Rows,0)->Secondary);
			Step=32;
			break;
		case 32:
			Test->TestTrue(TEXT("Mute button"),PC->Draft.Muted[0]);
			Click(Control(Menu->Rows,0)->Select);
			break;
		case 33:
		{
			Test->TestEqual(TEXT("Preview does not change volume"),PC->Draft.Volumes[0],50);
			auto* Row = Control(Menu->Rows,0);
			PC->Selected = PC->Items.IndexOfByKey(Row);
			MovePointer(View,Row->Select->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(.5f,.5f)));
			Test->TestTrue(TEXT("Hovering volume row"),Row->IsHovered());
			PC->Press(EAdventureKey::Left);
			Test->TestEqual(TEXT("Keyboard adjusts hovered volume row"),PC->Draft.Volumes[0],45);
			MovePointer(View,Menu->Tabs->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(.5f,.5f)));
			Tap(EKeys::Enter);
			break;
		}
		case 34:
			Test->TestEqual(TEXT("Keyboard preview does not change volume"),PC->Draft.Volumes[0],45);
			Click(Control(Menu->Tabs,1)->Select);
			Step=18;
			break;
		case 18:
			Test->TestEqual(TEXT("Video tab click"),PC->Tab,1);
			PC->Draft.Mode = PC->Draft.Mode == 2 ? 1 : 2;
			PC->ApplyDraft();
			Test->TestTrue(TEXT("Display confirmation"),Library->SecondsLeft()>0);
			After = Now+16;
			break;
		case 19:
			Test->TestTrue(TEXT("Display rollback"),Library->SecondsLeft()==0 &&
				int32(UGameUserSettings::GetGameUserSettings()->GetFullscreenMode()) == Library->Settings.Mode);
			Test->TestTrue(TEXT("Delete"),Library->DeleteSlot(EAdventureRecordType::Quick,1));
			Test->TestFalse(TEXT("Deleted slot empty"),Library->Find(EAdventureRecordType::Quick,1)->bExists);
			Test->TestTrue(TEXT("Load old save"),Library->LoadSlot(EAdventureRecordType::Manual,0));
			break;
		case 20:
			if (!Test->TestTrue(TEXT("Global progress survives load"),Story && Library->Progress->Endings.Num()==2)) return true;
			Tap(EKeys::B);
			Step=27;
			break;
		case 27:
			if (!Test->TestNotNull(TEXT("Story after reload"),Story)) return true;
			Test->TestTrue(TEXT("Remapped auto key"),Story->bAutoRead);
			Tap(EKeys::Tab);
			After = Now;
			break;
		case 28:
			Test->TestTrue(TEXT("Skip replaces auto"),Story && Story->bFastForward && !Story->bAutoRead);
			After = Now+1;
			break;
		case 29:
			Test->TestTrue(TEXT("Skip both known beats to title"),PC->Screen==EAdventureScreen::Title);
			return true;
		case 21:
			Test->TestFalse(TEXT("Protect existing"),Library->SaveSlot(EAdventureRecordType::Manual,0));
			Test->TestTrue(TEXT("Overwrite"),Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			break;
		case 22:
			Test->TestTrue(TEXT("Store damaged slot"),UGameplayStatics::SaveDataToSlot({1,2,3,4,5},Library->SlotName(EAdventureRecordType::Manual,1),0));
			Test->TestFalse(TEXT("Reject corrupt load"),Library->LoadSlot(EAdventureRecordType::Manual,1));
			Test->TestTrue(TEXT("Corrupt slot labeled"),!Library->Find(EAdventureRecordType::Manual,1)->Error.IsEmpty());
			Test->TestTrue(TEXT("Continue ignores corruption"),Library->MostRecent().Type==EAdventureRecordType::Manual && Library->MostRecent().Index==0);
			PC->Open(EAdventureScreen::Load);
			break;
		case 23:
			Shot(TEXT("Load"));
			Click(Control(Menu->Footer,1)->Select);
			Test->TestTrue(TEXT("Save while holding next page"),Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			break;
		case 24:
			Test->TestEqual(TEXT("Page click during save completion"),PC->Page,1);
			Test->TestTrue(TEXT("Remove corrupt save"),Library->DeleteSlot(EAdventureRecordType::Manual,1));
			Test->TestTrue(TEXT("Menu did not advance"),Story->CurrentBeat==CheckpointId);
			return true;
		}
		return false;
	}
};

bool FAdventureJourneyTest::RunTest(const FString& Parameters)
{
	FString Directory;
	if (!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Directory) || !Directory.StartsWith(TEXT("Saved/Journey")))
	{
		AddInfo(TEXT("Run with a throwaway -UserDir=Saved/Journey... to exercise writes and level travel."));
		return true;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FAdventureJourney(this,FParse::Param(FCommandLine::Get(),TEXT("ResumeJourney"))));
	return true;
}

#endif
