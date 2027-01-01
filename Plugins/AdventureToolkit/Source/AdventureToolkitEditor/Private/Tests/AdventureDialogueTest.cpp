#if WITH_DEV_AUTOMATION_TESTS

#include "AdventureDialogueWidget.h"
#include "AdventurePlayerComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Editor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Tests/AutomationEditorCommon.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintEditorSubsystem.h"

namespace
{
	// A real Widget Blueprint with only the required controls. No project assets or history.
	UClass* MakeLinearDialogueClass(bool bBindLineText)
	{
		const FString Name = TEXT("WBP_TestDialogue_") + FGuid::NewGuid().ToString();
		UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
		UWidgetBlueprint* BP = UWidgetBlueprintEditorSubsystem::CreateWidgetBlueprint(Package,
			*Name, BPTYPE_Normal, UAdventureDialogueWidget::StaticClass(), nullptr, NAME_None, false);
		auto AddControl = [BP](UClass* Type, FName ControlName)
		{
			UWidget* Control = BP->WidgetTree->ConstructWidget<UWidget>(Type, ControlName);
			Control->bIsVariable = true;
			BP->OnVariableAdded(ControlName);
			return Control;
		};
		UVerticalBox* Body = CastChecked<UVerticalBox>(AddControl(UVerticalBox::StaticClass(), TEXT("DialogueBody")));
		BP->WidgetTree->RootWidget = Body;
		if (bBindLineText)
		{
			Body->AddChild(AddControl(UTextBlock::StaticClass(), TEXT("LineText")));
		}
		Body->AddChild(AddControl(UButton::StaticClass(), TEXT("ContinueButton")));
		Body->AddChild(AddControl(UVerticalBox::StaticClass(), TEXT("ChoicesPanel")));
		// The compiler only warns about unbound controls on brand-new blueprints.
		BP->bIsNewlyCreated = false;
		FCompilerResultsLog Results;
		Results.SetSilentMode(!bBindLineText);
		FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipSave, &Results);
		Package->SetDirtyFlag(false);
		return BP->Status == BS_Error ? nullptr : BP->GeneratedClass.Get();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureDialogueTest, "Plugins.AdventureToolkit.DialogueAndSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckAdventureDialogue, FAdventureDialogueTest*, Test);

bool FAdventureDialogueTest::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("assign a concrete DialogueClass"), ELogVerbosity::Warning);
	AddExpectedMessage(TEXT("set ChoiceWidgetClass"), ELogVerbosity::Warning);
	AddExpectedMessage(TEXT("Check the sequence player and frame"), ELogVerbosity::Warning);
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckAdventureDialogue(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

bool FCheckAdventureDialogue::Update()
{
	UWorld* World = GEditor->PlayWorld;
	if (!World || !World->GetFirstPlayerController())
	{
		if (FPlatformTime::Seconds() - StartTime < 15.0)
		{
			return false;
		}
		Test->AddError(TEXT("Timed out waiting for a local PIE player"));
		return true;
	}
	APlayerController* Controller = World->GetFirstPlayerController();
	const bool bOriginalCursor = Controller->bShowMouseCursor;
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
	Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
	Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(10000), 48000);
	ALevelSequenceActor* Actor = nullptr;
	ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, Sequence, {}, Actor);
	if (!Test->TestNotNull(TEXT("Sequence player"), Player))
	{
		return true;
	}
	UAdventurePlayerComponent* Dialogue = NewObject<UAdventurePlayerComponent>(Controller);
	FAdventureBeat Line;
	Line.Line = FText::FromString(TEXT("Look up."));
	Line.Cue = EAdventureCue::HoldFrame;
	Line.SequenceFrame = 14;
	Player->Play();
	Test->TestFalse(TEXT("No implicit widget"), Dialogue->ShowLine(Controller, Line, Player));
	Test->TestTrue(TEXT("Failed setup leaves playback running"), Player->IsPlaying());
	Test->TestNull(TEXT("Missing LineText fails blueprint compilation"), MakeLinearDialogueClass(false));
	Dialogue->DialogueClass = MakeLinearDialogueClass(true);
	Dialogue->bShowMouseCursorDuringDialogue = true;
	Test->TestTrue(TEXT("Open the configured widget"), Dialogue->ShowLine(Controller, Line, Player));
	Test->TestTrue(TEXT("Show the cursor"), Controller->bShowMouseCursor);
	Test->TestFalse(TEXT("Hold stops playback"), Player->IsPlaying());
	Test->TestEqual(TEXT("Seek in display frames"), Player->GetCurrentTime().Time.GetFrame().Value, 14);
	UAdventureChapter* Branch = NewObject<UAdventureChapter>();
	Branch->Beats.Add(Branch->Entry).Choices.Add({ FText::FromString(TEXT("Again")), Branch->Entry });
	Test->TestFalse(TEXT("No choice class"), Dialogue->ShowDialogue(Controller, Branch, Player));
	FAdventureBeat Current;
	Test->TestTrue(TEXT("Old session retained"), Dialogue->GetCurrentBeat(Current) && Current.Line.EqualTo(Line.Line));
	Test->TestTrue(TEXT("Old cursor retained"), Controller->bShowMouseCursor);
	Test->TestTrue(TEXT("Close the panel"), Dialogue->Advance());
	Test->TestEqual(TEXT("Restore cursor"), bool(Controller->bShowMouseCursor), bOriginalCursor);
	Dialogue->bShowMouseCursorDuringDialogue = false;
	Line.Cue = EAdventureCue::PlayFromFrame;
	Line.SequenceFrame = 24;
	Test->TestTrue(TEXT("Open and play"), Dialogue->ShowLine(Controller, Line, Player));
	Test->TestEqual(TEXT("Leave cursor alone"), bool(Controller->bShowMouseCursor), bOriginalCursor);
	Test->TestTrue(TEXT("Playback resumed"), Player->IsPlaying());
	Test->TestEqual(TEXT("Play from frame"), Player->GetCurrentTime().Time.GetFrame().Value, 24);
	Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(FFrameTime::FromDecimal(36.25),EUpdatePositionMethod::Jump));
	Dialogue->SetReadingPaused(true);
	const auto Saved = Dialogue->ExportState();
	Test->TestTrue(TEXT("Paused overlay remembers playing"),Saved.bPlaying && !Player->IsPlaying());
	auto* Original = NewObject<UAdventureChapter>();
	Original->ChapterId = Saved.Chapter;
	Original->Beats.Add(Original->Entry,Line);
	Test->TestTrue(TEXT("Restore mid-sequence"),Dialogue->RestoreNode(Controller,Original,Player,Saved));
	Test->TestTrue(TEXT("Fractional frame restored before ticking"),FMath::IsNearlyEqual(Player->GetCurrentTime().Time.AsDecimal(),36.25,0.001));
	Test->TestTrue(TEXT("Restore resumes playback"),Player->IsPlaying());
	Test->TestEqual(TEXT("Restore keeps history"),Dialogue->GetState().History.Num(),1);
	Line.SequenceFrame = 58;
	Test->TestFalse(TEXT("End frame is exclusive"), Dialogue->ShowLine(Controller, Line, Player));
	Dialogue->CloseDialogue();
	Player->Stop();
	Actor->Destroy();
	return true;
}
#endif
