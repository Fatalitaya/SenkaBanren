#include "AdventureChapter.h"
#include "AdventureStorySession.h"
#include "Animation/AnimMontage.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "AdventureToolkit"

TSoftObjectPtr<UAnimMontage> UAdventureCharacter::GetEmotionMontage(FName Emotion) const
{
	return EmotionMontages.FindRef(Emotion);
}

FText FAdventureBeat::SpeakerName() const
{
	return Speaker.IsEmpty() && Character ? Character->DisplayName : Speaker;
}

TArray<FName> UAdventureChapter::GetBeatsForCharacter(const UAdventureCharacter* Character) const
{
	TArray<FName> Result;
	for (const auto& Pair : Beats)
	{
		if (Pair.Value.Character == Character)
		{
			Result.Add(Pair.Key);
		}
	}
	Result.Sort(FNameLexicalLess());
	return Result;
}

bool FAdventureCondition::Matches(const TMap<FName, int32>& Variables) const
{
	const int32* Current = Variables.Find(Variable);
	if (!Current) return false;
	switch (Comparison)
	{
	case EAdventureComparison::Equal: return *Current == Value;
	case EAdventureComparison::NotEqual: return *Current != Value;
	case EAdventureComparison::Less: return *Current < Value;
	case EAdventureComparison::AtLeast: return *Current >= Value;
	default: return false;
	}
}

bool UAdventureChapter::ValidVariables(const TMap<FName, int32>& Values) const
{
	for (const auto& Pair : Values)
	{
		if (Pair.Key.IsNone() || !InitialVariables.Contains(Pair.Key)) return false;
	}
	return true;
}

FAdventureBeat UAdventureChapter::Evaluate(FName Id, const TMap<FName, int32>& Variables) const
{
	FAdventureState State;
	FAdventureStorySession::Begin(State, *this);
	State.Node = Id;
	State.Variables.Append(Variables);
	return FAdventureStorySession::Evaluate(*this, State);
}

bool UAdventureChapter::ValidateChapter(TArray<FText>& OutErrors) const
{
	OutErrors.Reset();
	if (Entry.IsNone() || !Beats.Contains(Entry))
	{
		OutErrors.Add(FText::Format(LOCTEXT("Entry", "Entry beat {0} does not exist."), FText::FromName(Entry)));
	}

	for (const auto& Pair : Beats)
	{
		const FText Id = FText::FromName(Pair.Key);
		const FAdventureBeat& Beat = Pair.Value;
		auto Known = [&](EAdventureScope Scope, FName Name)
		{
			if (Name.IsNone()) return false;
			switch (Scope)
			{
			case EAdventureScope::Run: return InitialVariables.Contains(Name);
			case EAdventureScope::Chapter: return ChapterVariables.Contains(Name);
			case EAdventureScope::Scene: return SceneVariables.Contains(Name);
			case EAdventureScope::World:
			case EAdventureScope::CharacterActive: return true;
			default: return false;
			}
		};
		auto ValidateUpdates = [&](const auto& Source)
		{
			for (const auto& Change : Source.Changes)
				if (!Known(Change.Scope, Change.Variable))
					OutErrors.Add(FText::Format(LOCTEXT("Change", "Invalid change at {0}."), Id));
			for (const auto& Character : Source.CharacterUpdates)
				if (Character.CharacterId.IsNone())
					OutErrors.Add(FText::Format(LOCTEXT("Character", "Missing character ID at {0}."), Id));
		};
		ValidateUpdates(Beat);
		if (Beat.Exit != EAdventureExit::Normal && (!Beat.IsEnding() ||
			(Beat.Exit == EAdventureExit::SceneExit && Beat.Destination.IsNone())))
			OutErrors.Add(FText::Format(LOCTEXT("Exit", "Invalid exit at {0}."), Id));
		auto ValidateCondition = [&](const FAdventureCondition& Condition)
		{
			if (!Known(Condition.Scope, Condition.Variable) ||
				!StaticEnum<EAdventureComparison>()->IsValidEnumValue(int64(Condition.Comparison)))
			{
				OutErrors.Add(FText::Format(LOCTEXT("Condition", "Invalid condition at {0} on {1}."), Id, FText::FromName(Condition.Variable)));
			}
		};
		if (!ValidVariables(Beat.Assignments) || InitialVariables.Contains(NAME_None))
		{
			OutErrors.Add(FText::Format(LOCTEXT("Variables", "Invalid variable at {0}."), Id));
		}
		if (!Beat.Choices.IsEmpty() && !Beat.Choices.ContainsByPredicate([](const FAdventureChoice& Choice) { return Choice.Conditions.IsEmpty(); }))
		{
			OutErrors.Add(FText::Format(LOCTEXT("FallbackChoice", "Beat {0} needs an unconditional choice."), Id));
		}
		for (const FAdventureBranch& Branch : Beat.Branches)
		{
			ValidateCondition(Branch.Condition);
			for (const auto& Test : Branch.And) ValidateCondition(Test);
			if (Beat.Next.IsNone() || Branch.Target.IsNone() || !Beats.Contains(Branch.Target))
			{
				OutErrors.Add(FText::Format(LOCTEXT("Branch", "Beat {0} needs a valid branch and fallback."), Id));
			}
		}
		if (!Beat.Emotion.IsNone() && (!Beat.Character || Beat.Character->GetEmotionMontage(Beat.Emotion).IsNull()))
		{
			OutErrors.Add(FText::Format(LOCTEXT("Emotion", "Beat {0} has no character montage for {1}."), Id, FText::FromName(Beat.Emotion)));
		}
		if (Pair.Key.IsNone())
		{
			OutErrors.Add(LOCTEXT("Id", "Each beat needs a name."));
		}
		if (!Beat.Next.IsNone() && !Beat.Choices.IsEmpty())
		{
			OutErrors.Add(FText::Format(LOCTEXT("Mixed", "Beat {0} has both Next and Choices."), Id));
		}
		if (!Beat.Next.IsNone() && !Beats.Contains(Beat.Next))
		{
			OutErrors.Add(FText::Format(LOCTEXT("Next", "Beat {0} points to missing beat {1}."), Id, FText::FromName(Beat.Next)));
		}
		TSet<FName> Ids;
		for (int32 Index = 0; Index < Beat.Choices.Num(); ++Index)
		{
			const FAdventureChoice& Choice = Beat.Choices[Index];
			ValidateUpdates(Choice);
			if (!Choice.ChoiceId.IsNone() && Ids.Contains(Choice.ChoiceId))
				OutErrors.Add(FText::Format(LOCTEXT("ChoiceId", "Duplicate choice ID at {0}."), Id));
			Ids.Add(Choice.ChoiceId);
			for (const auto& Condition : Choice.Conditions) ValidateCondition(Condition);
			if (!ValidVariables(Choice.Assignments))
			{
				OutErrors.Add(FText::Format(LOCTEXT("ChoiceVariable", "Unknown choice variable at {0}."), Id));
			}
			if (Choice.Label.IsEmptyOrWhitespace() || Choice.Target.IsNone() || !Beats.Contains(Choice.Target))
			{
				OutErrors.Add(FText::Format(LOCTEXT("Choice", "Choice {1} on beat {0} needs a label and a valid target."), Id, Index + 1));
			}
		}
	}
	TSet<FName> Seen;
	TArray<FName> Pending = SceneEntries;
	Pending.Add(Entry);
	while (!Pending.IsEmpty())
	{
		const FName Id = Pending.Pop();
		const FAdventureBeat* Beat = Beats.Find(Id);
		if (!Beat || Seen.Contains(Id)) continue;
		Seen.Add(Id);
		Pending.Add(Beat->Next);
		for (const auto& Choice : Beat->Choices) Pending.Add(Choice.Target);
		for (const auto& Branch : Beat->Branches) Pending.Add(Branch.Target);
	}
	for (const auto& Pair : Beats)
	{
		if (!Seen.Contains(Pair.Key)) OutErrors.Add(FText::Format(LOCTEXT("Unreachable", "Unreachable beat {0}."), FText::FromName(Pair.Key)));
	}
	return OutErrors.IsEmpty();
}

bool UAdventureChapter::ResolveNext(FName From, int32 ChoiceIndex, FName& OutNext) const
{
	if (!Beats.Contains(From)) return false;
	FAdventureState State;
	FAdventureStorySession::Begin(State, *this);
	FAdventureStorySession::Enter(State, *this, From, 0);
	FAdventureChoice Choice;
	return FAdventureStorySession::ResolveNext(*this, State, ChoiceIndex, OutNext, Choice);
}

#if WITH_EDITOR
EDataValidationResult UAdventureChapter::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult BaseResult = Super::IsDataValid(Context);
	TArray<FText> Errors;
	if (!ValidateChapter(Errors))
	{
		for (const FText& Error : Errors)
		{
			Context.AddError(Error);
		}
		return EDataValidationResult::Invalid;
	}
	return BaseResult == EDataValidationResult::Invalid ? BaseResult : EDataValidationResult::Valid;
}
#endif

#undef LOCTEXT_NAMESPACE
