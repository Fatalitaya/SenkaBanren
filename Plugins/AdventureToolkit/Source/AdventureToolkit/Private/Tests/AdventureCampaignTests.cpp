#if WITH_DEV_AUTOMATION_TESTS

#include "AdventureCampaign.h"
#include "AdventureSaveSubsystem.h"
#include "AdventureSaveCodec.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureCampaignTest, "Plugins.AdventureToolkit.Campaign",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureCampaignTest::RunTest(const FString& Parameters)
{
	const auto* Campaign = LoadObject<UAdventureCampaign>(nullptr,
		TEXT("/Game/SenkaBanren/Demo/DA_SenkaCampaign.DA_SenkaCampaign"));
	if (!TestNotNull(TEXT("Campaign"), Campaign) || !TestEqual(TEXT("Two chapters"), Campaign->Chapters.Num(), 2)) return false;
	for (const auto& Entry : Campaign->Chapters)
	{
		const auto* Chapter = Entry.Chapter.LoadSynchronous();
		const auto* Scene = Entry.Scene();
		if (!TestNotNull(TEXT("Chapter"), Chapter) || !TestNotNull(TEXT("Scene"), Scene)) return false;
		TestEqual(TEXT("Stable chapter"), Chapter->GetChapterId(), Entry.ChapterId);
		TestTrue(TEXT("Map package"), FPackageName::DoesPackageExist(Scene->Map.ToSoftObjectPath().GetLongPackageName()));
		TestNotNull(TEXT("Sequence"), Scene->Shots.FindRef(Scene->DefaultShot).LoadSynchronous());
		TestEqual(TEXT("Both character definitions"), Scene->CastMembers.Num(), 2);
		TArray<FText> Errors;
		if (!Chapter->ValidateChapter(Errors))
			for (const auto& Error : Errors) AddError(Error.ToString());
	}
	const auto& First = *Campaign->Chapters[0].Chapter.Get();
	const auto& Next = *Campaign->Chapters[1].Chapter.Get();
	TestEqual(TEXT("Original count"), First.Beats.Num(), 12);
	const TMap<FName,FString> Original = {
		{"Start",TEXT("城沉下去的第七年，七号码头又收到了一声船笛。")},
		{"Listen",TEXT("两短，一长。听见了吗？是你姐姐那艘船的暗号。")},
		{"Answer",TEXT("可她出海那天，你说过，雾里什么声音都会绕回来。")},
		{"Cell",TEXT("还剩一格电。给灯塔，能亮三分钟。给我，够陪你等到明年。")},
		{"Promise",TEXT("要是把电给了灯塔，等她靠岸，我怎么叫醒你？")},
		{"Choice",TEXT("她知道怎么修我。你只管选。")},
		{"Ignite",TEXT("她要是问起来，就说我今天准时下班了。")},
		{"Echo",TEXT("灯亮了。第三分钟快走完时，海面上多了一盏小小的白灯。")},
		{"Dock",TEXT("“把扳手递给我。”姐姐跳下船，蹲在七号身边。“这家伙，怎么又把电用光了？”")},
		{"Stay",TEXT("你教过我吹那个暗号。来，我们一起。")},
		{"Whistle",TEXT("两短，一长。我们吹得参差不齐。雾里也回了两声，一高，一低。")},
		{"Watch",TEXT("七号把明年的值班表改了。守灯人那一栏，第一次写了两个名字。")}
	};
	for (const auto& Pair : Original)
		TestEqual(*Pair.Key.ToString(), First.Beats.FindRef(Pair.Key).Line.ToString(), Pair.Value);

	for (int32 Route = 0; Route < 2; ++Route)
	{
		FAdventureState State;
		FAdventureStorySession::Begin(State, First);
		FAdventureStorySession::Enter(State, First, First.Entry, 500);
		auto Advance = [&](const UAdventureChapter& Book, int32 Choice = INDEX_NONE)
		{
			FName Target;
			if (!FAdventureStorySession::Step(Book, State, Choice, Target) || Target.IsNone()) return false;
			FAdventureStorySession::Enter(State, Book, Target, 500);
			return true;
		};
		for (int32 I = 0; I < 5; ++I) TestTrue(TEXT("Original introduction"), Advance(First));
		if (!TestTrue(TEXT("First fork"), Advance(First, Route))) return false;
		const auto Decision = State.DecisionHistory.Last();
		auto* Reordered = DuplicateObject<UAdventureChapter>(&First, GetTransientPackage());
		Reordered->Beats.FindChecked("Choice").Choices.Swap(0,1);
		const auto& Selected = Reordered->Beats.FindChecked("Choice").Choices[1-Route];
		TestEqual(TEXT("Choice identity"), Decision.ChoiceId, Selected.ChoiceId);
		TestTrue(TEXT("Reordered graph edge"), State.Traversed.Contains(FAdventureRouteStep{"Choice", Selected.Target, 1-Route, Selected.ChoiceId}));
		TestTrue(TEXT("To result"), Advance(First) && Advance(First));
		TestEqual(TEXT("Original result"), State.Node, Route ? FName("Watch") : FName("Dock"));
		const auto Run = State.RunId;
		FAdventureStorySession::Begin(State, Next);
		FAdventureStorySession::Enter(State, Next, Next.Entry, 500);
		TestTrue(TEXT("Run carries across maps"), State.RunId == Run && State.DecisionHistory.Num() == 1);
		TestTrue(TEXT("Chapter-local visits"), State.Visits.Num() == 1 && State.Visits.FindRef("Start") == 1);
		TestTrue(TEXT("Retain previous chapter trail"), State.PreviousTrails.FindRef(First.GetChapterId()).Steps.Num()==8);
		TestEqual(TEXT("Power"), State.Variables.FindRef("Power"), Route+1);
		TestEqual(TEXT("Ferry visibility"), State.World.FindRef("Docked"), 1-Route);
		TestTrue(TEXT("Branch and merge"), Advance(Next) && Advance(Next) && Advance(Next) && Advance(Next));
		const auto Beat = FAdventureStorySession::Evaluate(Next, State);
		if (!TestEqual(TEXT("Filtered options"), Beat.Choices.Num(), 2)) return false;
		TestEqual(TEXT("Conditional option"), Beat.Choices[0].ChoiceId, Route ? FName("Together") : FName("Wake"));
		TestEqual(TEXT("Seven active"), State.Characters.FindRef("Seven").bActive, bool(Route));
		TestTrue(TEXT("Final choice"), Advance(Next, 0));
		TestEqual(TEXT("Chapter counter"), State.ChapterVariables.FindRef("Entries"), 1);
		TestTrue(TEXT("Finale"), Next.Beats.FindChecked(State.Node).Exit == EAdventureExit::Finale);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureHistoryTest, "Plugins.AdventureToolkit.HistoryAndVisits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureHistoryTest::RunTest(const FString& Parameters)
{
	auto* Book = NewObject<UAdventureChapter>();
	Book->SceneVariables.Add("Counter", 2);
	auto& Beat = Book->Beats.Add(Book->Entry);
	Beat.Next = Book->Entry;
	Beat.Line = FText::FromString(TEXT("值班记录"));
	Beat.Changes.Add({"Counter",EAdventureScope::Scene,-1,true});
	for (const int32 Limit : {0,200,201,500})
	{
		auto* Record = NewObject<UAdventureRecord>();
		Record->Version = 2;
		auto& State = Record->Slot.State;
		FAdventureStorySession::Begin(State, *Book);
		for (int32 I = 0; I <= 500; ++I) FAdventureStorySession::Enter(State, *Book, Book->Entry, Limit);
		const FString Name = TEXT("AdventureTest_") + FGuid::NewGuid().ToString();
		if (!TestTrue(TEXT("Write CRC record"), AdventureSave::SaveProfile(Record, Name))) return false;
		const auto* Loaded = AdventureSave::Decode<UAdventureRecord>(Name);
		UGameplayStatics::DeleteGameInSlot(Name,0);
		if (!TestNotNull(TEXT("Read CRC record"), Loaded)) return false;
		TestEqual(TEXT("History length"), Loaded->Slot.State.History.Num(), Limit);
		TestEqual(TEXT("Visit number"), Loaded->Slot.State.Visits.FindRef(Book->Entry), 501);
		TestEqual(TEXT("Signed delta"), Loaded->Slot.State.SceneVariables.FindRef("Counter"), -499);
	}
	return true;
}

#endif
