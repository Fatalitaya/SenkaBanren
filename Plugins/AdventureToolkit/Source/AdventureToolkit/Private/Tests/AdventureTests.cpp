#if WITH_DEV_AUTOMATION_TESTS

#include "AdventurePlayerComponent.h"
#include "Animation/AnimMontage.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventurePlaybackTest, "Plugins.AdventureToolkit.Playback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventurePlaybackTest::RunTest(const FString& Parameters)
{
	UAdventureChapter* Script = NewObject<UAdventureChapter>();
	Script->Beats.Add(Script->Entry).Next = TEXT("Fork");
	FAdventureBeat& Fork = Script->Beats.Add(TEXT("Fork"));
	Fork.Choices.Add({ FText::FromString(TEXT("Repeat")), Script->Entry });
	Fork.Choices.Add({ FText::FromString(TEXT("Leave")), TEXT("End") });
	Script->Beats.Add(TEXT("End")).Line = FText::FromString(TEXT("Goodbye"));

	UAdventurePlayerComponent* Player = NewObject<UAdventurePlayerComponent>();
	TestFalse(TEXT("No story is active"), Player->Advance());
	TestTrue(TEXT("Start"), Player->StartChapter(Script));
	TestFalse(TEXT("Linear beat rejects choices"), Player->Choose(0));
	TestTrue(TEXT("Advance"), Player->Advance());
	TestFalse(TEXT("Cannot skip a decision"), Player->Advance());
	TestFalse(TEXT("Reject invalid choice"), Player->Choose(2));
	TestFalse(TEXT("Bad start leaves the active story intact"), Player->StartChapter(NewObject<UAdventureChapter>()));
	TestEqual(TEXT("Still at fork"), Player->CurrentBeat, FName(TEXT("Fork")));
	TestTrue(TEXT("Loop to entry"), Player->Choose(0));
	TestEqual(TEXT("Entry"), Player->CurrentBeat, Script->Entry);
	TestTrue(TEXT("Revisit"), Player->Advance());
	TestEqual(TEXT("A loop retains one copy of each transition"), Player->GetState().Traversed.Num(), 2);
	TestTrue(TEXT("Take second branch"), Player->Choose(1));
	FAdventureBeat Beat;
	TestTrue(TEXT("Read line"), Player->GetCurrentBeat(Beat));
	TestEqual(TEXT("Line"), Beat.Line.ToString(), FString(TEXT("Goodbye")));
	TestTrue(TEXT("Finish"), Player->Advance());
	TestFalse(TEXT("Session cleared"), Player->GetCurrentBeat(Beat));
	TestFalse(TEXT("Cannot finish twice"), Player->Advance());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureValidationTest, "Plugins.AdventureToolkit.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureValidationTest::RunTest(const FString& Parameters)
{
	UAdventureChapter* Script = NewObject<UAdventureChapter>();
	TArray<FText> Errors;
	TestFalse(TEXT("Missing entry"), Script->ValidateChapter(Errors));
	FAdventureBeat& Entry = Script->Beats.Add(Script->Entry);
	Entry.Next = TEXT("Missing");
	TestFalse(TEXT("Broken link"), Script->ValidateChapter(Errors));
	Entry.Next = Script->Entry;
	Entry.Choices.Add({ FText::FromString(TEXT("Replay")), Script->Entry });
	TestFalse(TEXT("Ambiguous exit"), Script->ValidateChapter(Errors));
	Entry.Next = NAME_None;
	TestTrue(TEXT("Cycles are valid"), Script->ValidateChapter(Errors));
	TestTrue(TEXT("Previous errors cleared"), Errors.IsEmpty());
	Entry.Choices[0].Target = TEXT("Missing");
	TestFalse(TEXT("Missing choice target"), Script->ValidateChapter(Errors));
	Entry.Choices[0].Target = Script->Entry;
	Entry.Choices[0].Label = FText::FromString(TEXT("  "));
	TestFalse(TEXT("Blank choice label"), Script->ValidateChapter(Errors));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureCharacterTest, "Plugins.AdventureToolkit.Character",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureCharacterTest::RunTest(const FString& Parameters)
{
	UAdventureChapter* Chapter = NewObject<UAdventureChapter>();
	UAdventureCharacter* Character = NewObject<UAdventureCharacter>();
	Character->DisplayName = FText::FromString(TEXT("Guide"));
	FAdventureBeat& Beat = Chapter->Beats.Add(Chapter->Entry);
	Beat.Character = Character;
	Beat.Emotion = TEXT("Joy");
	TArray<FText> Errors;
	TestFalse(TEXT("Missing emotion"), Chapter->ValidateChapter(Errors));
	Character->EmotionMontages.Add(Beat.Emotion, NewObject<UAnimMontage>());
	TestTrue(TEXT("Known emotion"), Chapter->ValidateChapter(Errors));
	TestEqual(TEXT("Default speaker"), Beat.SpeakerName().ToString(), FString(TEXT("Guide")));
	Chapter->Beats.Add(TEXT("Narration"));
	TestEqual(TEXT("Filter by character"), Chapter->GetBeatsForCharacter(Character).Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureStateTest, "Plugins.AdventureToolkit.State",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureStateTest::RunTest(const FString& Parameters)
{
	auto* Script = NewObject<UAdventureChapter>();
	Script->InitialVariables.Add("Signal",0);
	auto& Start = Script->Beats.Add(Script->Entry);
	Start.Choices.Add({FText::FromString(TEXT("Call")),TEXT("Relay")});
	Start.Choices[0].Assignments.Add("Signal",1);
	Start.Choices.Add({FText::FromString(TEXT("Wait")),TEXT("Relay")});
	Start.Choices[1].Conditions.Add({TEXT("Signal"),EAdventureComparison::Equal,1});
	Start.Choices.Swap(0,1);
	auto& Relay = Script->Beats.Add("Relay");
	Relay.Next = "Silence";
	Relay.Branches.Add({{TEXT("Signal"),EAdventureComparison::AtLeast,1},TEXT("Reply")});
	Script->Beats.Add("Reply");
	Script->Beats.Add("Silence");
	auto* Player = NewObject<UAdventurePlayerComponent>();
	TestTrue(TEXT("Start"),Player->StartChapter(Script));
	FAdventureBeat Beat;
	Player->GetCurrentBeat(Beat);
	TestEqual(TEXT("Hidden choice"),Beat.Choices.Num(),1);
	const auto Fork = Player->ExportState();
	TestTrue(TEXT("Select"),Player->Choose(0));
	const auto Saved = Player->ExportState();
	TestTrue(TEXT("Shared target retains the original, unfiltered choice"),
		Saved.Traversed == TArray<FAdventureRouteStep>{{Script->Entry, TEXT("Relay"), 1}});
	TestTrue(TEXT("Condition"),Player->Advance());
	TestTrue(TEXT("Records the actual condition result"),
		Player->GetState().Traversed.Contains(FAdventureRouteStep{TEXT("Relay"), TEXT("Reply"), INDEX_NONE}));
	TestEqual(TEXT("Conditional target"),Player->CurrentBeat,FName("Reply"));
	TestTrue(TEXT("Restore"),Player->RestoreNode(nullptr,Script,nullptr,Saved));
	TestEqual(TEXT("History not duplicated"),Player->GetState().History.Num(),2);
	TestEqual(TEXT("Choice record"),Player->GetState().Decisions.Num(),1);
	TestTrue(TEXT("Rewind"),Player->RestoreNode(nullptr,Script,nullptr,Fork));
	TestEqual(TEXT("Rewind variable"),Player->GetState().Variables.FindRef("Signal"),0);
	TestTrue(TEXT("Rewind decisions"),Player->GetState().Decisions.IsEmpty());
	TestTrue(TEXT("Rewind route"),Player->GetState().Traversed.IsEmpty());
	FAdventureState Missing = Fork;
	Missing.Node = "Unknown";
	TestFalse(TEXT("Reject stale save"),Player->RestoreNode(nullptr,Script,nullptr,Missing));
	TestEqual(TEXT("Rejected restore preserves state"),Player->CurrentBeat,Script->Entry);
	TArray<FText> Errors;
	Script->Beats.Add("Island");
	TestFalse(TEXT("Unreachable"),Script->ValidateChapter(Errors));
	Script->Beats.Remove("Island");
	Script->Beats.FindChecked("Relay").Branches[0].Condition.Variable = "Unknown";
	TestFalse(TEXT("Invalid condition"),Script->ValidateChapter(Errors));
	return true;
}

#endif
