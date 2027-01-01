#if WITH_DEV_AUTOMATION_TESTS

#include "AdventureRoutes.h"
#include "AdventureSaveSubsystem.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAdventureRoutesTest, "Plugins.AdventureToolkit.RouteChart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAdventureRoutesTest::RunTest(const FString& Parameters)
{
	using namespace AdventureRoutes;
	auto* Chapter = NewObject<UAdventureChapter>();
	auto* Profile = NewObject<UAdventureProgress>();
	Chapter->Beats.Add(Chapter->Entry).Next = TEXT("Line");
	Chapter->Beats.Add(TEXT("Line")).Next = TEXT("Fork");
	auto& Fork = Chapter->Beats.Add(TEXT("Fork"));
	Fork.Choices.Add({ FText::FromString(TEXT("Secret")), TEXT("Gate") });
	Fork.Choices.Add({ FText::FromString(TEXT("Chosen")), TEXT("Gate") });
	auto& Gate = Chapter->Beats.Add(TEXT("Gate"));
	Gate.Branches.Add({ { TEXT("Signal"), EAdventureComparison::Equal, 1 }, Chapter->Entry });
	Gate.Next = TEXT("End");
	Chapter->Beats.Add(TEXT("End")).RouteTitle = FText::FromString(TEXT("Spoiler"));

	// Both endpoints have been seen, as in a pre-traversal profile. Neither choice is known.
	Profile->Seen = { Chapter->Entry, TEXT("Fork"), TEXT("Gate") };
	auto Chart = Build(*Chapter, *Profile, nullptr);
	if (!TestEqual(TEXT("One shared gate, distinct choice labels, folded line"), Chart.Nodes.Num(), 6)) return false;
	for (const auto& Node : Chart.Nodes)
	{
		TestFalse(TEXT("Unknown choices and ending stay masked"),
			Node.Title == TEXT("Secret") || Node.Title == TEXT("Chosen") || Node.Title == TEXT("Spoiler"));
		for (const auto& Link : Node.Links) TestTrue(TEXT("No inferred traversals"), Link.Trail == ETrail::Unknown);
	}
	TestEqual(TEXT("Ending counted once despite loop"), Chart.Endings, 1);
	TestEqual(TEXT("No endings visited"), Chart.Unlocked, 0);

	FAdventureState Run;
	Run.Chapter = Chapter->GetChapterId();
	Run.Node = TEXT("Gate");
	Run.Traversed = {
		{ Chapter->Entry, TEXT("Line") }, { TEXT("Line"), TEXT("Fork") }, { TEXT("Fork"), TEXT("Gate"), 1 }
	};
	Profile->Routes.Add(Run.Node, Run);
	Profile->Traversed.Add({ TEXT("Gate"), Chapter->Entry });
	Chart = Build(*Chapter, *Profile, &Run);
	if (!TestTrue(TEXT("Current gate displayed"), Chart.Nodes.IsValidIndex(Chart.Current))) return false;
	const auto& Here = Chart.Nodes[Chart.Current];
	TestTrue(TEXT("Gate can replay"), Here.bReplay && Here.Id == Run.Node);
	if (!TestEqual(TEXT("Conditional and fallback paths"), Here.Links.Num(), 2)) return false;
	TestTrue(TEXT("Earlier loop remains visible"), Here.Links[0].Target == 0 && Here.Links[0].Trail == ETrail::Explored);
	TestTrue(TEXT("Unknown ending"), Here.Links[1].Trail == ETrail::Unknown);
	TestTrue(TEXT("Both collapsed steps taken"), Chart.Nodes[0].Links[0].Trail == ETrail::Current);
	const auto& Choices = Chart.Nodes[Chart.Nodes[0].Links[0].Target].Links;
	if (!TestEqual(TEXT("Both paths retained"), Choices.Num(), 2)) return false;
	const auto& A = Chart.Nodes[Choices[0].Target];
	const auto& B = Chart.Nodes[Choices[1].Target];
	TestTrue(TEXT("Only the actual choice is disclosed"), A.Title != TEXT("Secret") && B.Title == TEXT("Chosen"));
	TestTrue(TEXT("Rejoin without duplicating destination"), A.Links[0].Target == Chart.Current && B.Links[0].Target == Chart.Current);
	TestTrue(TEXT("Ordered, separated lanes"), B.Position.Y - A.Position.Y >= 1 && Here.Position.X > B.Position.X);
	return true;
}

#endif
