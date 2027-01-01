#if WITH_DEV_AUTOMATION_TESTS

#include "AdventureGameMode.h"
#include "AdventureGameInstance.h"
#include "AdventureStorySubsystem.h"
#include "AdventureSceneDirector.h"
#include "AdventureSaveCodec.h"
#include "Components/SkeletalMeshComponent.h"
#include "AdventureMenuWidget.h"
#include "AdventureDialogueWidget.h"
#include "Camera/CameraActor.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/UniformGridPanel.h"
#include "Components/PanelWidget.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LevelStreaming.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "MoviePlayer.h"
#include "SceneView.h"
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
	TestEqual(TEXT("Window fits a 16:9 display"),FAdventureSettings::InitialWindowSize({1920,1080}),FIntPoint(1728,972));
	TestEqual(TEXT("Window fits an ultrawide display"),FAdventureSettings::InitialWindowSize({5120,1440}),FIntPoint(4608,1296));
	TestEqual(TEXT("Default scene aspect"),Values.GetSceneAspectRatio(),2.39f);
	Values.SceneAspect = EAdventureAspectRatio::TwoToOne;
	Values.SetRenderPath(true);
	TestTrue(TEXT("DX12 defaults"),Values.bUseLumenRT && Values.Scale==100 && Values.Quality[9]==3 && Values.Quality[10]==3);
	Values.SetRenderPath(false);
	TestTrue(TEXT("DX11 defaults"),!Values.bUseLumenRT && Values.Scale==80 && Values.Quality[9]==0 && Values.Quality[10]==0);
	TestEqual(TEXT("Restart preserves paths and removes old overrides"),
		FAdventureSettings::RestartArguments(TEXT("\"C:/My Game/Test.uproject\" -DX11 -game -UserDir=\"Saved/Player One\" -DeviceProfile=Windows -windowed -ResX=1280")),
		FString(TEXT("\"C:/My Game/Test.uproject\" -game -UserDir=\"Saved/Player One\"")));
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
	TestEqual(TEXT("Persistent scene aspect"),Restored->Settings.GetSceneAspectRatio(),2.f);
	TestEqual(TEXT("Reset defaults"),FAdventureSettings().Speed,30);
	TestEqual(TEXT("Manual slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Manual),60);
	TestEqual(TEXT("Quick slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Quick),3);
	TestEqual(TEXT("Auto slots"),UAdventureSaveSubsystem::Count(EAdventureRecordType::Auto),10);
	return true;
}

// Run three times in one fresh user directory on a DXR machine, without RHI overrides.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureRendererTest, "Adventure.Renderer",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAdventureRendererTest::RunTest(const FString& Parameters)
{
	FString Directory;
	if (!FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Directory) || !Directory.StartsWith(TEXT("Saved/JourneyRenderer")))
	{
		AddInfo(TEXT("Requires a throwaway -UserDir=Saved/JourneyRenderer..."));
		return true;
	}
	auto* View = GEngine->GameViewport.Get();
	auto* PC = View ? Cast<AAdventurePlayerController>(View->GetWorld()->GetFirstPlayerController()) : nullptr;
	if (!PC || !PC->Library || !PC->Menu) return false;
	auto* Library = PC->Library.Get();
	if (!Library->HasPreferences())
	{
		if (!TestTrue(TEXT("Display setup"),PC->Screen==EAdventureScreen::SetupDisplay)) return false;
		PC->Press(EAdventureKey::Down);
		PC->Press(EAdventureKey::Accept);
		PC->Press(EAdventureKey::Down);
		PC->Press(EAdventureKey::Accept);
		PC->Press(EAdventureKey::Accept);
		if (!TestTrue(TEXT("Windowed preview before restarting"),PC->Screen==EAdventureScreen::Video)) return false;
		PC->Back();
		if (!TestTrue(TEXT("Rollback returns to setup"),PC->Screen==EAdventureScreen::SetupDisplay && !Library->HasPreferences())) return false;
		PC->Press(EAdventureKey::Accept);
		PC->Press(EAdventureKey::Down);
		PC->Press(EAdventureKey::Accept);
		PC->Press(EAdventureKey::Accept);
		if (PC->Screen==EAdventureScreen::Video)
		{
			PC->Press(EAdventureKey::Down);
			PC->Press(EAdventureKey::Accept);
		}
		TestTrue(TEXT("Saved high preset"),Library->Settings.bUseLumenRT && Library->Settings.Quality[9]==3);
		TestEqual(TEXT("Aspect selected during setup"),Library->Settings.GetSceneAspectRatio(),2.f);
	}
	else
	{
		if (!TestTrue(TEXT("Restarted into title"),PC->Screen==EAdventureScreen::Title)) return false;
		TestEqual(TEXT("Renderer restart preserves aspect"),Library->Settings.GetSceneAspectRatio(),2.f);
		if (!TestFalse(TEXT("Requested renderer active"),Library->Settings.NeedsRestart())) return false;
		if (!Library->Settings.bUseLumenRT)
			return TestTrue(TEXT("DX11 restored"),Library->Settings.Quality[9]==0 && !Library->IsLumenUnavailable());
		TestTrue(TEXT("Hardware Lumen active"),FAdventureSettings::SupportsLumen() && Library->Settings.Quality[9]==3);
		PC->Open(EAdventureScreen::Settings);
		PC->Draft.SetRenderPath(false);
		PC->ApplyDraft();
	}
	if (!TestTrue(TEXT("Restart offered"),PC->Screen==EAdventureScreen::Restart)) return false;
	PC->Back();
	return TestTrue(TEXT("Defer restart"),PC->Screen==EAdventureScreen::Title);
}

// Run in standalone -game twice with the same temporary -UserDir (see README).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureJourneyTest, "Adventure.Journey",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

class FAdventureJourney : public IAutomationLatentCommand
{
	FAdventureJourneyTest* Test;
	int32 Step = 0;
	double After = 0;
	double Limit = FPlatformTime::Seconds()+180;
	FKey Held;
	TOptional<FVector2f> MouseDown;
	int32 OriginalSpeed = 0;
	FAdventureState Checkpoint;
	FName Fork;
	FName FirstEnding;
	FDateTime BeforeReplay;
	int32 BeforeReplayAuto = -1;
	int32 BeforeResumeAuto = -1;
	FAdventureState Morning;
	FVector CameraStart = FVector::ZeroVector;
	TStrongObjectPtr<UAdventurePlayerComponent> LongDialogue;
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
	FAdventureJourney(FAdventureJourneyTest* InTest,bool bResume) : Test(InTest), Step(bResume ? 0 : -8), bRestart(bResume) {}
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
		const auto* Book = Library->Journey->FirstChapter();
		if (Fork.IsNone())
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
		if (Step == -8 || Step == 0 || Step == 12 || Step == 17)
		{
			const auto* Camera = Cast<ACameraActor>(PC->GetViewTarget());
			const FName Scene(*Library->Game->StoryMap.ToSoftObjectPath().GetLongPackageName());
			const auto* Pier = UGameplayStatics::GetStreamingLevel(PC,Scene);
			Test->TestTrue(TEXT("Title has its own camera"),Camera && Camera->GetLevel()==PC->GetWorld()->PersistentLevel);
			Test->TestTrue(TEXT("Pier visible behind menu"),Pier && Pier->IsLevelVisible() && !Menu->Poster);
			Test->TestFalse(TEXT("Title does not start the story"),Story!=nullptr);
		}
		if (Step == -8 || Step == 0 || Step == 5 || Step == 10 || Step == 39)
		{
			FSceneViewProjectionData Projection;
			if (!Test->TestTrue(TEXT("Player projection"),PC->GetLocalPlayer()->GetProjectionData(View->Viewport,Projection))) return true;
			const FIntRect Frame = Projection.GetConstrainedViewRect();
			const FIntRect Viewport = Projection.GetViewRect();
			const float Ratio = (bRestart || Step==39) ? 2.f : 2.39f;
			Test->TestEqual(TEXT("Selected scene aspect"),Library->Settings.GetSceneAspectRatio(),Ratio);
			Test->TestTrue(TEXT("Scene projection"),FMath::Abs(Frame.Width() - Frame.Height()*Ratio) <= 1.2f);
			Test->TestTrue(TEXT("Frame fills one viewport axis"),Frame.Width()==Viewport.Width() || Frame.Height()==Viewport.Height());
			const FIntPoint Offset = (Frame.Min-Viewport.Min) - (Viewport.Max-Frame.Max);
			Test->TestTrue(TEXT("Frame centered"),FMath::Abs(Offset.X)<=1 && FMath::Abs(Offset.Y)<=1);
		}
		if (((Step>=1 && Step<=11) || (Step>=13 && Step<=16) || (Step>=21 && Step<=24)) && !Story)
		{
			Test->AddError(FString::Printf(TEXT("Demo did not start at step %d"),Step));
			return true;
		}
		// Keep each screen visible through the render that services the screenshot.
		if (Step==0 && PC->HideNoticeAt > Now) return false;
		if (!bCaptured && (Step==0 || Step==5 || Step==10 || Step==18))
		{
			bCaptured=true;
			if (Step==0) Shot(bRestart ? TEXT("Title2To1") : TEXT("Title"));
			else Shot(Step==5 ? TEXT("Choice") : Step==10 ? TEXT("Checkpoint") : TEXT("Video"));
			return false;
		}
		bCaptured=false;
		auto VerifyMorning = [&](int32 Power)
		{
			if (!Test->TestTrue(TEXT("Independent morning map"), Story && Story->Director.IsValid() &&
				UGameplayStatics::GetCurrentLevelName(PC,true) == TEXT("Lvl_MorningPier") &&
				Library->Chapter->GetChapterId() == TEXT("MorningPier"))) return false;
			const auto State = Story->ExportState();
			auto* Director = Story->Director.Get();
			const auto* Seven = Director->Characters.FindRef("Seven").Get();
			const auto* Hull = Director->Objects.FindRef("Docked").Get();
			const auto* Mesh = Seven ? Seven->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
			Test->TestTrue(TEXT("Sequencer camera"), Cast<ACameraActor>(PC->GetViewTarget()) && State.ShotId=="Dawn");
			Test->TestTrue(TEXT("Seven pose and animation"), Mesh && Mesh->bPauseAnims == (Power==1));
			Test->TestTrue(TEXT("Ferry follows state"), Hull && Hull->IsHidden() == (Power==2));
			Test->TestEqual(TEXT("Carried Power"), State.Variables.FindRef("Power"),Power);
			Test->TestEqual(TEXT("Carried Seven"),State.Characters.FindRef("Seven").bActive,Power==2);
			Test->AddInfo(FString::Printf(TEXT("MorningPier Power=%d node=%s run=%s resume=%d"),
				Power,*State.Node.ToString(),*State.RunId.ToString(),bRestart));
			return true;
		};
		auto CheckMenu = [&](EAdventureScreen Page)
		{
			PC->Open(Page);
			PC->ToggleFullscreen();
			Test->TestTrue(TEXT("Preview opened"), PC->Screen == EAdventureScreen::Video);
			PC->Back();
			Test->TestTrue(TEXT("Preview returned to page"), PC->Screen == Page);
			PC->Back();
			Test->TestTrue(TEXT("Page returned to dialogue"), PC->Screen == EAdventureScreen::Play);
		};
		switch (Step++)
		{
		case -8:
			for (const TCHAR* Name : {TEXT("SenkaRecordV1.sav"),TEXT("AdventureRecordV1.sav")})
			{
				const FString Fixture = FPaths::ProjectDir()/TEXT("Tests/Fixtures")/Name;
				TArray<uint8> Bytes;
				if (!Test->TestTrue(TEXT("Load historical fixture"),FFileHelper::LoadFileToArray(Bytes,*Fixture))) return true;
				const FString Slot = TEXT("JourneyImport");
				if (!UGameplayStatics::SaveDataToSlot(Bytes,Slot,0)) { Test->AddError(TEXT("Stage import failed")); return true; }
				auto* Old = AdventureSave::Decode<UAdventureRecord>(Slot);
				UGameplayStatics::DeleteGameInSlot(Slot,0);
				if (!Test->TestTrue(Name,Old && Old->Version==1 && Library->Compatible(Old->Slot.State,1))) return true;
				const auto& Imported = Old->Slot.State;
				Test->TestTrue(TEXT("Preserve Echo"),Imported.Node=="Echo" && Imported.Frame>=700 && Imported.bPlaying &&
					Imported.VisibleCharacters>0 && Imported.History.Num()==8 && Imported.Variables.FindRef("Power")==1);
				Test->TestTrue(TEXT("Migrate unambiguous choice"),Imported.DecisionHistory.Num()==1 &&
					Imported.DecisionHistory[0].ChoiceId=="LightBeacon" && Imported.World.FindRef("Docked")==1);
				Test->AddInfo(FString::Printf(TEXT("Migrated %s to %s"), Name, *Imported.Scene.ToString()));
			}
			Test->TestTrue(TEXT("Menu and controls are widget blueprints"),
				Menu->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint) &&
				Control(Menu->Options,0)->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
			if (!Test->TestTrue(TEXT("First launch starts with display"),PC->Screen==EAdventureScreen::SetupDisplay)) return true;
			Shot(TEXT("SetupDisplay"));
			break;
		case -7:
			Click(Control(Menu->Options,1)->Select);
			break;
		case -6:
			if (!Test->TestTrue(TEXT("Window choice is provisional"),PC->Screen==EAdventureScreen::SetupAspect && PC->Draft.Mode==2)) return true;
			PC->Back();
			Test->TestTrue(TEXT("Back to display"),PC->Screen==EAdventureScreen::SetupDisplay && !Library->HasPreferences());
			PC->Press(EAdventureKey::Accept);
			break;
		case -5:
			if (!Test->TestTrue(TEXT("Borderless then aspect"),PC->Screen==EAdventureScreen::SetupAspect && PC->Draft.Mode==1)) return true;
			Shot(TEXT("SetupAspect"));
			break;
		case -4:
			PC->Press(EAdventureKey::Accept);
			PC->Back();
			Test->TestTrue(TEXT("Back to aspect"),PC->Screen==EAdventureScreen::SetupAspect && !Library->HasPreferences());
			PC->Press(EAdventureKey::Accept);
			break;
		case -3:
			if (!Test->TestTrue(TEXT("Aspect then quality"),PC->Screen==EAdventureScreen::SetupQuality && PC->Draft.Mode==1)) return true;
			Shot(TEXT("SetupQuality"));
			break;
		case -2:
			Click(Control(Menu->Options,1)->Select);
			break;
		case -1:
			if (PC->Screen==EAdventureScreen::Video) Click(Control(Menu->Options,1)->Select);
			break;
		case 0:
			if (!Test->TestTrue(TEXT("Title"),PC->Screen == EAdventureScreen::Title)) return true;
			Test->TestTrue(TEXT("Preferences committed"),Library->HasPreferences());
			Test->TestTrue(TEXT("DX11 quality persisted"),!Library->Settings.bUseLumenRT && Library->Settings.Quality[2]==1);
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
				Test->TestTrue(TEXT("Global backup recovered both chapters"),Library->Progress->Chapters.Num()==2);
				BeforeResumeAuto = Library->Latest(EAdventureRecordType::Auto);
				for (int32 Power : {1,2})
				{
					const auto* Saved = Library->Find(EAdventureRecordType::Manual,Power+1);
					if (!Test->TestTrue(TEXT("Morning save across launches"),Saved->Valid() &&
						Saved->State.Chapter=="MorningPier" && Saved->State.Variables.FindRef("Power")==Power)) return true;
				}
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
			FCoreUObjectDelegates::PreLoadMap.Remove(LoadCheck);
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
			Shot(TEXT("History"));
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
		{
			if (!Test->TestEqual(TEXT("Stops at choice"),Story->CurrentBeat,Fork)) return true;
			auto* Panel = Story->GetPanel();
			auto* ChoicesPanel = CastChecked<UPanelWidget>(Panel->GetWidgetFromName(TEXT("ChoicesPanel")));
			auto* Transcript = Panel->GetWidgetFromName(TEXT("HistoryPanel"));
			Test->TestTrue(TEXT("Dialogue, history and choices are widget blueprints"),
				Panel->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint) &&
				Transcript && Transcript->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint) &&
				ChoicesPanel->GetChildAt(0)->GetClass()->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
			Test->TestFalse(TEXT("Auto paused"),Story->bAutoRead);
			Test->TestTrue(TEXT("Choice autosave"),Library->Latest(EAdventureRecordType::Auto)==1);
			const FIntPoint OriginalSize = View->Viewport->GetSizeXY();
			PC->Open(EAdventureScreen::Pause);
			PC->Open(EAdventureScreen::Settings);
			Control(Menu->Tabs,1)->Click();
			Control(Menu->Rows,2)->Click();
			Test->TestTrue(TEXT("Aspect draft only"),PC->Draft.SceneAspect==EAdventureAspectRatio::TwoToOne &&
				Library->Settings.SceneAspect==EAdventureAspectRatio::Scope && PC->Draft.Resolution==Library->Settings.Resolution);
			PC->ApplyDraft();
			if (!Test->TestTrue(TEXT("Aspect applies without display preview or restart"),PC->Screen==EAdventureScreen::Pause &&
				!Library->SecondsLeft() && !Library->IsRestartPending())) return true;
			Test->TestEqual(TEXT("Unchanged viewport"),View->Viewport->GetSizeXY(),OriginalSize);
			PC->Back();
			After = Now+2.3;
			Step = 39;
			break;
		}
		case 39:
			Shot(TEXT("Choice2To1"));
			break;
		case 40:
			Step = 6;
			Click(ChoiceButton(Story->GetPanel(),1));
			Mouse(View,ChoiceButton(Story->GetPanel(),0),IE_Released);
			if (!Test->TestEqual(TEXT("Dragging between choices cancels"),Story->CurrentBeat,Fork)) return true;
			Click(ChoiceButton(Story->GetPanel(),0));
			Test->TestEqual(TEXT("Wait for release"),Story->CurrentBeat,Fork);
			break;
		case 6:
			if (!Test->TestEqual(TEXT("First route"),Story->CurrentBeat,Choices[0].Target)) return true;
			Test->TestFalse(TEXT("Focus returned after click"),Story->GetPanel()->HasUserFocusedDescendants(PC));
			// Applying the aspect draft also restored the player's normal text speed.
			FinishLine();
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
			Shot(TEXT("Pause"));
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
			Test->TestTrue(TEXT("Restores current route across launches"), !State.Traversed.IsEmpty() && State.Traversed == Checkpoint.Traversed);
			Test->TestEqual(TEXT("Restore skips autosave"),Library->Latest(EAdventureRecordType::Auto),BeforeResumeAuto);
			Advance();
			break;
		}
		case 11:
			FirstEnding = Story->CurrentBeat;
			Test->TestTrue(TEXT("First ending"),Library->Progress->Endings.Contains(FirstEnding));
			Advance();
			Step=60;
			break;
		case 60:
			if (!VerifyMorning(1)) return true;
			Advance();
			Advance();
			Advance();
			Advance();
			FinishLine();
			Test->TestTrue(TEXT("Conditional repair"),Story->Choose(0));
			Test->TestEqual(TEXT("Sister route"),Story->CurrentBeat,FName("Reply"));
			Advance();
			Step=12;
			break;
		case 12:
			if (!Test->TestTrue(TEXT("Back at title"),!Story)) return true;
			BeforeReplay = Library->MostRecent().SavedAt;
			BeforeReplayAuto = Library->Latest(EAdventureRecordType::Auto);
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
			if (!Test->TestTrue(TEXT("Routes hotkey opens the flowchart"),PC->Screen==EAdventureScreen::Routes && PC->Items.Num()>1)) return true;
			Shot(TEXT("Routes"));
			break;
		case 16:
		{
			const int32 Here = PC->Selected;
			PC->Press(EAdventureKey::Accept);
			const bool bMultiple = PC->Screen==EAdventureScreen::Snapshots;
			if (bMultiple) PC->Press(EAdventureKey::Accept);
			if (!Test->TestTrue(TEXT("Replay requires confirmation"),PC->Screen==EAdventureScreen::Prompt)) return true;
			PC->Press(EAdventureKey::Cancel);
			if (bMultiple)
			{
				Test->TestTrue(TEXT("Cancel returns to snapshots"),PC->Screen==EAdventureScreen::Snapshots);
				PC->Back();
			}
			Test->TestTrue(TEXT("Cancelling restores focused node"),PC->Screen==EAdventureScreen::Routes && Here==PC->Selected);
			Tap(EKeys::Escape);
			Step=38;
			break;
		}
		case 38:
			if (!Test->TestTrue(TEXT("Escape returns from routes"),PC->Screen==EAdventureScreen::Play)) return true;
			PC->Open(EAdventureScreen::Pause);
			PC->ReturnToTitle();
			Step=17;
			break;
		case 17:
			Test->TestFalse(TEXT("Normal return"),Story!=nullptr);
			Test->TestEqual(TEXT("Replay exit leaves autosave unchanged"),Library->Latest(EAdventureRecordType::Auto),BeforeReplayAuto);
			Test->TestTrue(TEXT("Continue preserved"),Library->MostRecent().SavedAt==BeforeReplay);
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
			PC->Draft.SceneAspect = EAdventureAspectRatio::Scope;
			PC->ApplyDraft();
			Test->TestTrue(TEXT("Display confirmation"),Library->SecondsLeft()>0);
			After = Now+16;
			break;
		case 19:
			Test->TestEqual(TEXT("Display rollback preserves aspect"),Library->Settings.GetSceneAspectRatio(),2.f);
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
			if (!VerifyMorning(1)) return true;
			Test->TestTrue(TEXT("Load second route across launches"), Library->LoadSlot(EAdventureRecordType::Manual,3));
			Step=61;
			break;
		case 61:
			if (!VerifyMorning(2)) return true;
			Test->TestEqual(TEXT("Restored merged checkpoint"),Story->CurrentBeat,FName("Choice"));
			FinishLine();
			Test->TestTrue(TEXT("Duty response"),Story->Choose(0));
			Test->TestEqual(TEXT("Roster ending"),Story->CurrentBeat,FName("Roster"));
			Advance();
			break;
		case 62:
			if (!Test->TestTrue(TEXT("Final return to title"),!Story)) return true;
			Test->TestTrue(TEXT("Load first route across launches"),Library->LoadSlot(EAdventureRecordType::Manual,2));
			break;
		case 63:
		{
			if (!VerifyMorning(1)) return true;
			const auto Matches = Library->SnapshotsFor("MorningPier","Choice");
			if (!Test->TestTrue(TEXT("Independent merged snapshots"),Matches.Num()>=2)) return true;
			Test->TestTrue(TEXT("Prioritize current run"), Library->Archive->Checkpoints[Matches[0]].RunId==Story->GetState().RunId);
			const int32* Other = Matches.FindByPredicate([&](int32 I)
			{
				return Library->Archive->Checkpoints[I].Snapshot.Variables.FindRef("Power")==2;
			});
			if (!Test->TestTrue(TEXT("Other branch available"),Other!=nullptr)) return true;
			BeforeReplay=Library->MostRecent().SavedAt;
			Test->TestTrue(TEXT("Choose alternate snapshot"),Library->ReplayCheckpoint(*Other));
			break;
		}
		case 64:
			if (!VerifyMorning(2)) return true;
			Test->TestTrue(TEXT("Cross-map replay"),Library->ReplayCheckpoint(Library->SnapshotsFor("LastLight","Choice")[0]));
			break;
		case 65:
			Test->TestTrue(TEXT("Restored first chapter from second"),Story && Story->CurrentBeat=="Choice" && Library->Chapter==Book);
			Test->TestTrue(TEXT("Continue still preserved"),Library->MostRecent().SavedAt==BeforeReplay);
			return true;
		case 21:
			Test->TestFalse(TEXT("Protect existing"),Library->SaveSlot(EAdventureRecordType::Manual,0));
			Test->TestTrue(TEXT("Overwrite"),Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			break;
		case 22:
			Test->TestTrue(TEXT("Store damaged slot"),UGameplayStatics::SaveDataToSlot({1,2,3,4,5},Library->SlotName(EAdventureRecordType::Manual,1),0));
			Test->TestFalse(TEXT("Reject corrupt load"),Library->LoadSlot(EAdventureRecordType::Manual,1));
			Test->TestFalse(TEXT("Refuse to overwrite damaged slot"), Library->SaveSlot(EAdventureRecordType::Manual,1,true));
			Test->TestTrue(TEXT("Corrupt slot labeled"),!Library->Find(EAdventureRecordType::Manual,1)->Error.IsEmpty());
			Test->TestTrue(TEXT("Continue ignores corruption"),Library->MostRecent().Type==EAdventureRecordType::Manual && Library->MostRecent().Index==0);
			PC->Open(EAdventureScreen::Load);
			break;
		case 23:
		{
			const auto Size = Control(Menu->Cards,0)->Preview->GetCachedGeometry().GetLocalSize();
			Test->TestTrue(TEXT("Readable 16:9 thumbnail"),Size.X >= 140 && FMath::IsNearlyEqual(Size.X/Size.Y,16.f/9.f,.02f));
			Shot(TEXT("Load"));
			Click(Control(Menu->Footer,1)->Select);
			Test->TestTrue(TEXT("Save while holding next page"),Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			break;
		}
		case 24:
			Test->TestEqual(TEXT("Page click during save completion"),PC->Page,1);
			Test->TestTrue(TEXT("Remove corrupt save"),Library->DeleteSlot(EAdventureRecordType::Manual,1));
			Test->TestTrue(TEXT("Menu did not advance"),Story->CurrentBeat==CheckpointId);
			PC->Open(EAdventureScreen::Routes);
			Step=41;
			break;
		case 41:
			Shot(TEXT("RoutesPartial"));
			break;
		case 42:
		{
			// Stress the real project blueprint without changing the session or saving synthetic progress.
			Menu->SetVisibility(ESlateVisibility::Collapsed);
			LongDialogue.Reset(NewObject<UAdventurePlayerComponent>(PC));
			LongDialogue->DialogueClass = Story->DialogueClass;
			LongDialogue->ConfigureReading(0, 2, true, 1.5f, .95f);
			auto* Chapter = NewObject<UAdventureChapter>();
			auto& Entry = Chapter->Beats.Add(Chapter->Entry);
			FString Text;
			for (int32 I=0; I<11; ++I)
			{
				Text += TEXT("码头的灯亮了，远处的船正在靠岸。");
				Entry.Choices.Add({FText::AsNumber(I+1),TEXT("Done")});
			}
			Entry.Line = FText::FromString(Text);
			Chapter->Beats.Add(TEXT("Done"));
			if (!Test->TestTrue(TEXT("Open long dialogue"),LongDialogue->ShowDialogue(PC,Chapter,nullptr))) return true;
			break;
		}
		case 43:
			LongDialogue->GetPanel()->NavigateChoice(-1);
			After = Now+.45;
			break;
		case 44:
		{
			auto* Panel = LongDialogue->GetPanel();
			auto* Target = ChoiceButton(Panel,10);
			if (Test->TestNotNull(TEXT("Eleventh choice"),Target))
			{
				const auto Pos = Target->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(.5f,.5f));
				Test->TestTrue(TEXT("Keyboard scrolls final choice into view at 150%"),MovePointer(View,Pos).ContainsWidget(Target->GetCachedWidget().Get()));
			}
			Shot(TEXT("LongChoices"));
			break;
		}
		case 45:
		{
			Test->TestTrue(TEXT("Confirm past the nine shortcut keys"),LongDialogue->GetPanel()->AcceptChoice());
			const auto& Edges = LongDialogue->GetState().Traversed;
			Test->TestTrue(TEXT("Wrapped to the last choice"),Edges.Num()==1 && Edges[0].ChoiceIndex==10);
			LongDialogue->CloseDialogue();
			LongDialogue.Reset();
			Menu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			PC->Open(EAdventureScreen::Play);
			CheckMenu(EAdventureScreen::History);
			CheckMenu(EAdventureScreen::Routes);
			CheckMenu(EAdventureScreen::Save);
			CheckMenu(EAdventureScreen::Load);
			Advance();
			Advance();
			break;
		}
		case 46:
			if (!VerifyMorning(1)) return true;
			Test->TestTrue(TEXT("Entry camera moving"), Story->ExportState().bPlaying);
			PC->Open(EAdventureScreen::Pause);
			Morning = Story->ExportState();
			After = Now + 1.5;
			break;
		case 47:
			Test->TestEqual(TEXT("Morning camera paused"),Story->ExportState().Frame,Morning.Frame);
			PC->Back();
			CameraStart = PC->GetViewTarget()->GetActorLocation();
			FinishLine();
			Shot(TEXT("MorningPier"));
			After = Now + .75;
			break;
		case 48:
			Test->TestTrue(TEXT("Sequencer moves the camera"),FVector::Distance(CameraStart,PC->GetViewTarget()->GetActorLocation())>1);
			Advance();
			Advance();
			Advance();
			Advance();
			FinishLine();
			Test->TestEqual(TEXT("Convergence"),Story->CurrentBeat,FName("Choice"));
			Step=55;
			break;
		case 55:
			Step=49;
			Test->TestTrue(TEXT("Separate first route save"), Library->SaveSlot(EAdventureRecordType::Manual,2));
			break;
		case 49:
			BeforeReplay = Library->MostRecent().SavedAt;
			Test->TestTrue(TEXT("Cross chapter replay"),Library->ReplayCheckpoint(Library->SnapshotsFor("LastLight","Choice")[0]));
			break;
		case 50:
			if (!Test->TestTrue(TEXT("Temporary run"),Story && Library->IsReplaying() && Story->GetState().RunId!=Morning.RunId)) return true;
			FinishLine();
			Story->Choose(1);
			Advance();
			Advance();
			Advance();
			break;
		case 51:
			if (PC->GetWorld()->GetTimeSeconds()<1.5) { Step=51; return false; }
			if (!VerifyMorning(2)) return true;
			FinishLine();
			Shot(TEXT("MorningDuty"));
			Step=56;
			break;
		case 56:
			Step=52;
			Advance();
			Advance();
			Advance();
			Advance();
			FinishLine();
			Test->TestFalse(TEXT("No quick save during replay"), Library->SaveSlot(EAdventureRecordType::Quick));
			Test->TestFalse(TEXT("No overwrite during replay"), Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			Test->TestTrue(TEXT("Rejected saves preserve continuation"),Library->IsReplaying() && Library->MostRecent().SavedAt==BeforeReplay);
			Test->TestTrue(TEXT("Manual promotion requested"),Library->SaveSlot(EAdventureRecordType::Manual,3));
			Test->TestTrue(TEXT("Still temporary until written"),Library->IsReplaying());
			break;
		case 52:
			Test->TestTrue(TEXT("Successful promotion"),!Library->IsReplaying() && Library->MostRecent().Index==3 &&
				Library->MostRecent().Type==EAdventureRecordType::Manual);
			Test->TestTrue(TEXT("Keep Echo for next launch"), Library->LoadSlot(EAdventureRecordType::Manual,0));
			break;
		case 53:
			Test->TestTrue(TEXT("Restore Echo as continue target"), Library->SaveSlot(EAdventureRecordType::Manual,0,true));
			break;
		case 54:
			Test->TestTrue(TEXT("Both chapters persisted"), Library->Progress->Chapters.Num()==2);
			Library->Flush();
			{
				// Exercise startup recovery in the second process in this disposable profile.
				const FString Name = Library->Game->SlotPrefix + TEXT("_Progress");
				TArray<uint8> Bytes;
				Test->TestTrue(TEXT("Create recovery fixture"), UGameplayStatics::LoadDataFromSlot(Bytes,Name,0) &&
					UGameplayStatics::SaveDataToSlot(Bytes,Name+TEXT("_Backup"),0) &&
					UGameplayStatics::SaveDataToSlot({1,2,3,4,5},Name,0));
			}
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
