#include "AdventureRoutes.h"

#include "AdventureGameMode.h"
#include "AdventureStorySubsystem.h"
#include "AdventureGameInstance.h"
#include "Components/HorizontalBox.h"
#include "AdventureMenuWidget.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/NativeWidgetHost.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

namespace AdventureRoutes
{
	// Visit the children in reverse order so the first written choice stays on top.
	// Removing back edges only for ranking places merges after all their predecessors.
	static void Arrange(TArray<FNode>& Nodes)
	{
		struct FVisit { int32 Index; int32 Remaining; };
		TArray<FVisit> Stack;
		TArray<int32> Finished;
		Finished.Init(INDEX_NONE, Nodes.Num());
		TArray<int32> Order;
		auto Visit = [&](int32 Index)
		{
			Finished[Index] = 0;
			Stack.Add({ Index, Nodes[Index].Links.Num() });
		};
		Visit(0);
		while (!Stack.IsEmpty())
		{
			auto& Top = Stack.Last();
			if (Top.Remaining > 0)
			{
				const int32 Child = Nodes[Top.Index].Links[--Top.Remaining].Target;
				if (Finished[Child] == INDEX_NONE) Visit(Child);
			}
			else
			{
				Finished[Top.Index] = Order.Add(Top.Index);
				Stack.Pop(EAllowShrinking::No);
			}
		}

		// A fork fans out around its parent. A shared destination sits between its inputs.
		TArray<int32> Inputs;
		Inputs.SetNumZeroed(Nodes.Num());
		TArray<float> NextLane;
		NextLane.Init(-FLT_MAX, Nodes.Num());
		float TopLane = 0;
		for (int32 I = Order.Num() - 1; I >= 0; --I)
		{
			auto& Node = Nodes[Order[I]];
			auto& Pos = Node.Position;
			float& Next = NextLane[int32(Pos.X)];
			Pos.Y = FMath::Max(Next, Pos.Y / FMath::Max(1, Inputs[Order[I]]));
			TopLane = FMath::Min(TopLane, Pos.Y);
			Next = Pos.Y + 1;
			for (int32 K = 0; K < Node.Links.Num(); ++K)
			{
				const int32 Target = Node.Links[K].Target;
				if (Finished[Target] >= I) continue;
				auto& Child = Nodes[Target].Position;
				Child.X = FMath::Max(Child.X, Pos.X + 1);
				Child.Y += Pos.Y + K - .5f * (Node.Links.Num() - 1);
				++Inputs[Target];
			}
		}
		for (auto& Node : Nodes) Node.Position.Y -= TopLane;
	}

	FChart Build(const UAdventureChapter& Chapter, const UAdventureProgress& Progress, const FAdventureState* Run)
	{
		FChart Chart;
		if (!Chapter.Beats.Contains(Chapter.Entry)) return Chart;

		TSet<FAdventureRouteStep> AllSteps(Progress.Traversed);
		TSet<FAdventureRouteStep> ThisRun;
		TSet<FName> Active;
		if (Run)
		{
			Active.Add(Run->Node);
			for (const auto& Step : Run->Traversed)
			{
				ThisRun.Add(Step);
				Active.Add(Step.From);
				Active.Add(Step.To);
			}
		}
		auto TrailOf = [&](const FAdventureRouteStep& Step)
		{
			if (ThisRun.Contains(Step)) return ETrail::Current;
			return AllSteps.Contains(Step) ? ETrail::Explored : ETrail::Unknown;
		};

		TMap<FName, int32> Incoming;
		for (const auto& Pair : Chapter.Beats)
		{
			const auto& Beat = Pair.Value;
			for (const auto& Choice : Beat.Choices) ++Incoming.FindOrAdd(Choice.Target);
			for (const auto& Branch : Beat.Branches) ++Incoming.FindOrAdd(Branch.Target);
			if (!Beat.Next.IsNone()) ++Incoming.FindOrAdd(Beat.Next);
		}

		TMap<FName, int32> Index;
		auto NodeFor = [&](FName Id)
		{
			if (const auto* Existing = Index.Find(Id)) return *Existing;
			const auto& Beat = Chapter.Beats.FindChecked(Id);
			const int32 Number = Chart.Nodes.AddDefaulted();
			Index.Add(Id, Number);
			auto& Node = Chart.Nodes[Number];
			Node.Id = Id;
			const bool bKnown = Active.Contains(Id) || Progress.Seen.Contains(Id);
			if (Run && Run->Node == Id) Chart.Current = Number;
			Node.Trail = Active.Contains(Id) ? ETrail::Current : bKnown ? ETrail::Explored : ETrail::Unknown;
			if (Beat.IsEnding() && Beat.Exit != EAdventureExit::SceneExit)
			{
				++Chart.Endings;
				if (Progress.Endings.Contains(Id)) ++Chart.Unlocked;
			}
			if (!bKnown)
			{
				Node.Title = TEXT("未探索");
				return Number;
			}

			const auto* State = Progress.Routes.Find(Id);
			Node.bReplay = State && State->Node == Id && State->Chapter == Chapter.GetChapterId();
			if (Beat.Exit == EAdventureExit::SceneExit) Node.Type = TEXT("转场");
			else if (Beat.IsEnding()) Node.Type = TEXT("结局");
			else if (!Beat.Choices.IsEmpty()) Node.Type = TEXT("选择");
			else if (!Beat.Branches.IsEmpty()) Node.Type = TEXT("条件分支");
			else if (Id == Chapter.Entry) Node.Type = TEXT("起点");
			else if (Beat.bCheckpoint) Node.Type = TEXT("检查点");
			else Node.Type = Incoming.FindRef(Id) > 1 ? TEXT("汇合") : TEXT("剧情");
			Node.Title = (Beat.RouteTitle.IsEmpty() ? Beat.Line : Beat.RouteTitle).ToString();
			if (Node.Title.IsEmpty()) Node.Title = Node.Type;
			return Number;
		};

		NodeFor(Chapter.Entry);
		for (const auto Id : Chapter.SceneEntries) if (Chapter.Beats.Contains(Id)) NodeFor(Id);
		for (int32 I = 0; I < Chart.Nodes.Num(); ++I)
		{
			const FName Id = Chart.Nodes[I].Id;
			if (Id.IsNone()) continue; // Separate choice labels for converging branches.
			const auto& Beat = Chapter.Beats.FindChecked(Id);
			auto Connect = [&](FName To, int32 ChoiceIndex, FString Caption)
			{
				// Fold plain dialogue chains, preserving the weakest evidence along the path.
				// Seeing both endpoints never proves that this particular choice was taken.
				ETrail Trail = TrailOf({ Id, To, ChoiceIndex, ChoiceIndex == INDEX_NONE ? NAME_None : Beat.Choices[ChoiceIndex].ChoiceId });
				if (ChoiceIndex != INDEX_NONE && Trail != ETrail::Unknown)
					Caption = Beat.Choices[ChoiceIndex].Label.ToString();
				while (const auto* Next = Chapter.Beats.Find(To))
				{
					if (To == Chapter.Entry || (Run && Run->Node == To) || Next->IsKey() ||
						!Next->Branches.IsEmpty() || !Next->RouteTitle.IsEmpty() || Incoming.FindRef(To) > 1) break;
					Trail = FMath::Min(Trail, TrailOf({ To, Next->Next, INDEX_NONE }));
					To = Next->Next;
				}
				if (To.IsNone() || !Chapter.Beats.Contains(To)) return;
				int32 Target = NodeFor(To);
				// A conditional loop back to the entrance already has an unambiguous arrow.
				if (To == Chapter.Entry && ChoiceIndex == INDEX_NONE) Caption.Reset();
				if (!Caption.IsEmpty() && (Incoming.FindRef(To) > 1 || To == Chapter.Entry))
				{
					// Keep both labels if two different options rejoin at the same node.
					auto& Label = Chart.Nodes.AddDefaulted_GetRef();
					Label.Title = MoveTemp(Caption);
					Label.Type = TEXT("分支");
					Label.Trail = Trail;
					Label.Links.Add({ Target, Trail });
					Target = Chart.Nodes.Num() - 1;
				}
				else Chart.Nodes[Target].Caption = MoveTemp(Caption);
				Chart.Nodes[I].Links.Add({ Target, Trail });
			};
			for (int32 K = 0; K < Beat.Choices.Num(); ++K)
				Connect(Beat.Choices[K].Target, K, FString::Printf(TEXT("未知选择 %d"), K + 1));
			TArray<FName> Targets;
			for (const auto& Branch : Beat.Branches) Targets.AddUnique(Branch.Target);
			if (!Beat.Next.IsNone()) Targets.AddUnique(Beat.Next);
			for (int32 K = 0; K < Targets.Num(); ++K)
				Connect(Targets[K], INDEX_NONE, Targets.Num() > 1 ? FString::Printf(TEXT("分支 %d"), K + 1) : FString());
		}
		Arrange(Chart.Nodes);
		return Chart;
	}

	static const FVector2f CardSize(264, 106);
	static const FVector2f CellSize(332, 218);
	static const FVector2f Margin(32, 116);
	static const FLinearColor CurrentTint(.12f, .84f, 1.f);
	static const FLinearColor SeenTint(.57f, .72f, .85f);
	static const FLinearColor LockedTint(.27f, .36f, .46f);

	static FVector2f CardPosition(const FNode& Node)
	{
		return Node.Position * CellSize + Margin;
	}

	// One non-interactive layer behind the accessible UMG controls. Longer links and
	// loops have dedicated tracks below the chart, never passing through a button.
	class SConnections final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SConnections) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FChart& Chart)
		{
			for (const auto& Node : Chart.Nodes)
				Extent = Extent.ComponentMax(CardPosition(Node) + CardSize + FVector2f(Margin.X, 28));
			for (const auto& Node : Chart.Nodes)
			{
				const FVector2f Start = CardPosition(Node) + FVector2f(CardSize.X, CardSize.Y / 2);
				for (const auto& Link : Node.Links)
				{
					const auto& Target = Chart.Nodes[Link.Target];
					const FVector2f End = CardPosition(Target) + FVector2f(0, CardSize.Y / 2);
					auto& Line = Lines.AddDefaulted_GetRef();
					Line.Trail = Link.Trail;
					Line.Points.Add(Start);
					if (Target.Position.X != Node.Position.X + 1)
					{
						Line.Points.Add({Start.X + 18, Start.Y});
						Line.Points.Add({Start.X + 18, Extent.Y});
						Line.Points.Add({End.X - 18, Extent.Y});
						Line.Points.Add({End.X - 18, End.Y});
						Extent.Y += 18;
					}
					else if (Start.Y != End.Y)
					{
						Line.Points.Add({Start.X + 28, Start.Y});
						Line.Points.Add({Start.X + 28, End.Y});
					}
					Line.Points.Add(End - FVector2f(5, 0));
				}
			}
			Lines.Sort([](const FLine& A, const FLine& B){ return A.Trail < B.Trail; });
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Extent); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
			FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			const auto Paint = Geometry.ToPaintGeometry();
			for (const auto& Line : Lines)
			{
				const bool bCurrent = Line.Trail == ETrail::Current;
				const bool bLocked = Line.Trail == ETrail::Unknown;
				const FLinearColor Tint = Style.GetColorAndOpacityTint() * (bCurrent ? CurrentTint : bLocked ? LockedTint : SeenTint);
				const float Weight = bCurrent ? 4.f : 2.5f;
				if (bLocked)
					FSlateDrawElement::MakeDashedLines(Elements, Layer, Paint, TArray<FVector2f>(Line.Points), ESlateDrawEffect::None, Tint, Weight, 6);
				else
					FSlateDrawElement::MakeLines(Elements, Layer, Paint, Line.Points, ESlateDrawEffect::None, Tint, true, Weight);
				const FVector2f Tip = Line.Points.Last();
				FSlateDrawElement::MakeLines(Elements, Layer, Paint, TArray<FVector2f>{ Tip - FVector2f(9, 7), Tip, Tip - FVector2f(9, -7) },
					ESlateDrawEffect::None, Tint, true, Weight);
			}
			return Layer;
		}

	private:
		struct FLine { TArray<FVector2f> Points; ETrail Trail; };
		TArray<FLine> Lines;
		FVector2f Extent = FVector2f::ZeroVector;
	};
}

int32 AAdventurePlayerController::RouteNeighbor(int32 Direction, bool bHorizontal) const
{
	// The graph's traversal order differs from its screen layout at forks and merges.
	const auto* From = Cast<UCanvasPanelSlot>(Items[Selected]->Slot);
	if (!From) return (Selected + Direction + Items.Num()) % Items.Num();
	int32 Best = !bHorizontal && Direction > 0 ? Items.Num()-1 : Selected;
	double Distance = TNumericLimits<double>::Max();
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		const auto* To = Cast<UCanvasPanelSlot>(Items[I]->Slot);
		if (!To) continue;
		const FVector2D Delta = To->GetPosition() - From->GetPosition();
		const double Forward = Direction * (bHorizontal ? Delta.X : Delta.Y);
		if (Forward <= 0) continue;
		const double Across = bHorizontal ? Delta.Y : Delta.X;
		const double Cost = Forward + FMath::Abs(Across) * 1.5;
		if (Cost < Distance)
		{
			Distance = Cost;
			Best = I;
		}
	}
	return Best;
}

void AAdventurePlayerController::RevealRoute(UAdventureControlWidget* Row)
{
	auto* Canvas = Cast<UCanvasPanel>(Row->GetParent());
	if (!Canvas) return;
	if (auto* Across = Cast<UScrollBox>(Canvas->GetParent()))
		Across->ScrollWidgetIntoView(Row, false, EDescendantScrollDestination::Center);
	Menu->Scroll->ScrollWidgetIntoView(Row, false, EDescendantScrollDestination::Center);
}

void AAdventurePlayerController::DrawRoutes(bool bKeepFocus)
{
	using namespace AdventureRoutes;
	const auto* Requested = Library->Journey->Book(RouteChapter);
	const auto& Book = Requested ? *Requested : *Library->Chapter;
	const bool bCurrentChapter = &Book == Library->Chapter;
	auto* View = Library->Progress.Get();
	if (!bCurrentChapter)
	{
		View = NewObject<UAdventureProgress>();
		Library->PopulateView(*View, Book.GetChapterId());
	}
	FAdventureState PreviousRun;
	const FAdventureState* Run = Story ? &Story->GetState() : nullptr;
	if (!bCurrentChapter && Run)
	{
		PreviousRun.Traversed = Run->PreviousTrails.FindRef(Book.GetChapterId()).Steps;
		Run = &PreviousRun;
	}
	const auto Chart = AdventureRoutes::Build(Book, *View, Run);
	Menu->Heading->SetText(FText::FromString(TEXT("剧情路线    /    ") + Book.Title.ToString()));
	Menu->Notes->SetText(FText::FromString(FString::Printf(
		TEXT("已解锁结局 %d / %d     青色线表示本轮路线，虚线表示尚无记录。选择标有「回放」的节点可重玩。"), Chart.Unlocked, Chart.Endings)));
	if (Chart.Nodes.IsEmpty())
	{
		Menu->Notes->SetText(FText::FromString(TEXT("当前章节没有可显示的路线。")));
		return;
	}

	auto* Across = NewObject<UScrollBox>(Menu);
	Across->SetOrientation(Orient_Horizontal);
	Across->SetAllowOverscroll(false);
	Across->SetAllowRightClickDragScrolling(false);
	Menu->Rows->AddChildToVerticalBox(Across)->SetHorizontalAlignment(HAlign_Center);
	auto* Canvas = NewObject<UCanvasPanel>(Menu);
	Across->AddChild(Canvas);
	auto* Host = NewObject<UNativeWidgetHost>(Menu);
	Host->SetVisibility(ESlateVisibility::HitTestInvisible);
	Host->SetContent(SNew(SConnections, Chart));
	Canvas->AddChildToCanvas(Host)->SetAutoSize(true);

	UAdventureControlWidget* CurrentRow = nullptr;
	for (int32 I = 0; I < Chart.Nodes.Num(); ++I)
	{
		const auto& Node = Chart.Nodes[I];
		const bool bHere = Chart.Current == I;
		TFunction<void()> Replay;
		if (Node.bReplay)
		{
			Replay = [this, Id = Node.Id]()
			{
				const auto Matches = Library->SnapshotsFor(RouteChapter, Id);
				if (Matches.Num() == 1) PromptReplay(Matches[0]);
				else if (Matches.Num() > 1)
				{
					SnapshotNode = Id;
					Open(EAdventureScreen::Snapshots);
				}
			};
		}
		FString Detail = Node.Type;
		if (bHere) Detail += TEXT(" · 当前");
		else if (Node.Trail == ETrail::Current) Detail += TEXT(" · 本轮");
		else if (Node.Trail == ETrail::Explored) Detail += TEXT(" · 已探索");
		if (Node.bReplay) Detail += TEXT(" · 回放");
		auto* Row = Add(Canvas, Node.Title.Replace(TEXT("\n"), TEXT(" ")), MoveTemp(Replay), Detail);
		const auto Pos = CardPosition(Node);
		auto* Cell = CastChecked<UCanvasPanelSlot>(Row->Slot);
		Cell->SetPosition(FVector2D(Pos));
		Cell->SetSize(FVector2D(CardSize));
		Row->SetClipping(EWidgetClipping::ClipToBounds);
		Row->SetActive(Node.Trail == ETrail::Current);
		Row->Label->SetAutoWrapText(false);
		Row->Label->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		Row->Detail->SetAutoWrapText(true);
		Row->Detail->SetColorAndOpacity(FSlateColor(Node.Trail == ETrail::Current ? CurrentTint : SeenTint));
		Row->SetToolTipText(FText::FromString(Node.Title));
		if (!Node.bReplay)
		{
			// Static waypoints should still be readable without the engine's disabled tint.
			Row->Select->SetIsEnabled(true);
			Row->Select->SetVisibility(ESlateVisibility::HitTestInvisible);
			Row->SetVisibility(ESlateVisibility::Visible);
			Row->Label->SetColorAndOpacity(FSlateColor(SeenTint));
		}
		if (bHere)
		{
			CurrentRow = Row;
			if (!bKeepFocus && Node.bReplay) Selected = Items.IndexOfByKey(Row);
		}

		if (Node.Caption.IsEmpty()) continue;
		auto* Caption = NewObject<UTextBlock>(Menu);
		Caption->SetText(FText::FromString(Node.Caption));
		Caption->SetToolTipText(Caption->GetText());
		auto Font = Row->Detail->GetFont();
		Font.Size = 15;
		Caption->SetFont(Font);
		Caption->SetColorAndOpacity(FSlateColor(Node.Trail == ETrail::Current ? CurrentTint : SeenTint));
		Caption->SetJustification(ETextJustify::Center);
		Caption->SetAutoWrapText(true);
		Caption->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		Caption->SetClipping(EWidgetClipping::ClipToBounds);
		Caption->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		auto* Slot = Canvas->AddChildToCanvas(Caption);
		Slot->SetPosition(FVector2D(Pos.X - 12, Pos.Y - 56));
		Slot->SetSize(FVector2D(CardSize.X + 24, 54));
	}
	if (const auto* Campaign = Library->Game->Campaign.Get())
	{
		for (const auto& Entry : Campaign->Chapters)
		{
			if (Entry.ChapterId == RouteChapter || !Library->Progress->Chapters.Contains(Entry.ChapterId)) continue;
			if (const auto* Other = Entry.Chapter.LoadSynchronous())
				Add(Menu->Footer, Other->Title.ToString(), [this, Id = Entry.ChapterId]() { RouteChapter = Id; Draw(); });
		}
	}
	if (!bKeepFocus && CurrentRow) RevealRoute(CurrentRow);
	else if (Items.IsValidIndex(Selected)) RevealRoute(Items[Selected]);
}

void AAdventurePlayerController::PromptReplay(int32 Index)
{
	const auto& Point = Library->Archive->Checkpoints[Index];
	const auto* Book = Library->Journey->Book(Point.Node.ChapterId);
	const auto& Beat = Book->Beats.FindChecked(Point.Node.BeatId);
	const auto Title = Beat.RouteTitle.IsEmpty() ? Beat.Line : Beat.RouteTitle;
	Ask(FString::Printf(TEXT("从「%s」重玩？"), *Title.ToString()), [this, Index]()
	{
		if (!Library->ReplayCheckpoint(Index)) Toast(TEXT("无法恢复该节点"));
	});
}

void AAdventurePlayerController::DrawSnapshots()
{
	Menu->Heading->SetText(FText::FromString(TEXT("选择回放记录")));
	Menu->Notes->SetText(FText::FromString(TEXT("回放时暂停自动和快速存档。另存到空白槽位即可保留新路线。")));
	for (const int32 Index : Library->SnapshotsFor(RouteChapter, SnapshotNode))
	{
		const auto& Point = Library->Archive->Checkpoints[Index];
		const auto& State = Point.Snapshot;
		FString ChoiceLabel;
		if (!State.DecisionHistory.IsEmpty())
		{
			const auto& Last = State.DecisionHistory.Last();
			if (const auto* Book = Library->Journey->Book(Last.Source.ChapterId))
				if (const auto* Beat = Book->Beats.Find(Last.Source.BeatId))
					for (const auto& Choice : Beat->Choices)
						if (Choice.ChoiceId == Last.ChoiceId) ChoiceLabel = Choice.Label.ToString();
		}
		const FString Label = FString::Printf(TEXT("%s %s  ·  第 %d 次到达"),
			Point.RunId == Library->Journey->RunId() ? TEXT("本轮") : TEXT("周目"),
			*Point.RunId.ToString().Left(6), Point.Visit);
		Add(Menu->Rows, Label, [this, Index]() { PromptReplay(Index); }, ChoiceLabel);
	}
}
