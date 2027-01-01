#include "AdventureStorySession.h"

namespace
{
	bool Matches(const FAdventureRunState& State, const FAdventureCondition& Test)
	{
		switch (Test.Scope)
		{
		case EAdventureScope::Scene: return Test.Matches(State.SceneVariables);
		case EAdventureScope::Chapter: return Test.Matches(State.ChapterVariables);
		case EAdventureScope::World: return Test.Matches(State.World);
		case EAdventureScope::CharacterActive:
			if (const auto* Character = State.Characters.Find(Test.Variable))
				return Test.Matches({{Test.Variable, Character->bActive ? 1 : 0}});
			return false;
		default: return Test.Matches(State.Variables);
		}
	}

	template<class T>
	void Apply(FAdventureRunState& State, const T& Source)
	{
		State.Variables.Append(Source.Assignments);
		for (const auto& Update : Source.CharacterUpdates)
			State.Characters.Add(Update.CharacterId, Update);
		for (const auto& Change : Source.Changes)
		{
			auto* Values = &State.Variables;
			switch (Change.Scope)
			{
			case EAdventureScope::Scene: Values = &State.SceneVariables; break;
			case EAdventureScope::Chapter: Values = &State.ChapterVariables; break;
			case EAdventureScope::World: Values = &State.World; break;
			case EAdventureScope::CharacterActive:
			{
				auto& Person = State.Characters.FindOrAdd(Change.Variable);
				Person.CharacterId = Change.Variable;
				Person.bActive = Change.Value != 0;
				continue;
			}
			default: break;
			}
			int32& Value = Values->FindOrAdd(Change.Variable);
			Value = Change.bAdd ? Value + Change.Value : Change.Value;
		}
	}
}

void FAdventureStorySession::Begin(FAdventureState& State, const UAdventureChapter& Book, FName Scene)
{
	if (!State.RunId.IsValid()) State.RunId = FGuid::NewGuid();
	if (State.Chapter != Book.GetChapterId())
	{
		if (!State.Chapter.IsNone())
			State.PreviousTrails.Add(State.Chapter, {MoveTemp(State.Traversed), MoveTemp(State.Visits)});
		State.Chapter = Book.GetChapterId();
		State.ChapterVariables = Book.ChapterVariables;
		auto Trail = State.PreviousTrails.FindRef(State.Chapter);
		State.PreviousTrails.Remove(State.Chapter);
		State.Traversed = MoveTemp(Trail.Steps);
		State.Visits = MoveTemp(Trail.Visits);
	}
	for (const auto& Pair : Book.InitialVariables) State.Variables.FindOrAdd(Pair.Key, Pair.Value);
	State.Scene = Scene.IsNone() ? State.Chapter : Scene;
	State.SceneVariables = Book.SceneVariables;
	State.Node = NAME_None;
	State.ShotId = NAME_None;
	State.AnimationTimes.Reset();
	State.Frame = 0;
	State.bHasSequence = State.bPlaying = false;
}

void FAdventureStorySession::Enter(FAdventureState& State, const UAdventureChapter& Book, FName Node, int32 HistoryLimit)
{
	State.Node = Node;
	++State.Visits.FindOrAdd(Node);
	const auto& Beat = Book.Beats.FindChecked(Node);
	Apply(State, Beat);
	if (!Beat.ShotId.IsNone()) State.ShotId = Beat.ShotId;
	if (Beat.Character && !Beat.Character->CharacterId.IsNone() && !Beat.Emotion.IsNone())
	{
		auto& Person = State.Characters.FindOrAdd(Beat.Character->CharacterId);
		Person.CharacterId = Beat.Character->CharacterId;
		Person.Emotion = Beat.Emotion;
	}
	const int32 Limit = FMath::Clamp(HistoryLimit, 0, MaxHistory);
	if (Limit)
	{
		const FString Speaker = Beat.SpeakerName().ToString();
		const FString Line = Beat.Line.ToString();
		State.History.Add(Speaker.IsEmpty() ? Line : Speaker + TEXT("   ") + Line);
	}
	if (State.History.Num() > Limit) State.History.RemoveAt(0, State.History.Num() - Limit);
}

FAdventureBeat FAdventureStorySession::Evaluate(const UAdventureChapter& Book, const FAdventureRunState& State)
{
	FAdventureBeat Beat = Book.Beats.FindRef(State.Node);
	auto Fails = [&](const FAdventureCondition& Test) { return !Matches(State, Test); };
	for (int32 I = 0; I < Beat.Choices.Num(); ++I) Beat.Choices[I].SourceIndex = I;
	Beat.Choices.RemoveAll([&](const auto& Choice) { return Choice.Conditions.ContainsByPredicate(Fails); });
	for (const auto& Branch : Beat.Branches)
	{
		if (Matches(State, Branch.Condition) && !Branch.And.ContainsByPredicate(Fails))
		{
			Beat.Next = Branch.Target;
			break;
		}
	}
	return Beat;
}

bool FAdventureStorySession::ResolveNext(const UAdventureChapter& Book, const FAdventureRunState& State,
	int32 Index, FName& Next, FAdventureChoice& Selected)
{
	const auto* Original = Book.Beats.Find(State.Node);
	if (!Original) return false;
	const auto Beat = Evaluate(Book, State);
	if (Original->Choices.IsEmpty())
	{
		if (Index != INDEX_NONE) return false;
		Next = Beat.Next;
		return Next.IsNone() || Book.Beats.Contains(Next);
	}
	if (!Beat.Choices.IsValidIndex(Index) || !Beat.Next.IsNone()) return false;
	Selected = Beat.Choices[Index];
	Next = Selected.Target;
	return !Next.IsNone() && Book.Beats.Contains(Next);
}

void FAdventureStorySession::ApplyChoice(FAdventureRunState& State, const FAdventureChoice& Choice)
{
	Apply(State, Choice);
	State.Decisions.Add(Choice.Target);
	State.DecisionHistory.Add({{State.Chapter, State.Node}, Choice.ChoiceId,
		{State.Chapter, Choice.Target}, State.Visits.FindRef(State.Node)});
}

bool FAdventureStorySession::Step(const UAdventureChapter& Book, FAdventureRunState& State, int32 Index, FName& Next)
{
	FAdventureChoice Selected;
	if (!ResolveNext(Book, State, Index, Next, Selected)) return false;
	if (Next.IsNone()) return true;
	FAdventureRouteStep Edge{State.Node, Next, Selected.SourceIndex, Selected.ChoiceId};
	State.Traversed.RemoveSingle(Edge);
	State.Traversed.Add(Edge);
	if (Index != INDEX_NONE) ApplyChoice(State, Selected);
	return true;
}
