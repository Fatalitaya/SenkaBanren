#include "AdventureChapter.h"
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
	FAdventureBeat Beat = Beats.FindRef(Id);
	for (int32 I = 0; I < Beat.Choices.Num(); ++I) Beat.Choices[I].SourceIndex = I;
	Beat.Choices.RemoveAll([&](const FAdventureChoice& Choice)
	{
		return Choice.Conditions.ContainsByPredicate([&](const FAdventureCondition& Test) { return !Test.Matches(Variables); });
	});
	for (const FAdventureBranch& Branch : Beat.Branches)
	{
		if (Branch.Condition.Matches(Variables))
		{
			Beat.Next = Branch.Target;
			break;
		}
	}
	return Beat;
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
		auto ValidateCondition = [&](const FAdventureCondition& Condition)
		{
			if (Condition.Variable.IsNone() || !InitialVariables.Contains(Condition.Variable) ||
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
		for (int32 Index = 0; Index < Beat.Choices.Num(); ++Index)
		{
			const FAdventureChoice& Choice = Beat.Choices[Index];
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
	TArray<FName> Pending{ Entry };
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
	const FAdventureBeat* Beat = Beats.Find(From);
	if (!Beat)
	{
		return false;
	}
	if (Beat->Choices.IsEmpty())
	{
		if (ChoiceIndex != INDEX_NONE || (!Beat->Next.IsNone() && !Beats.Contains(Beat->Next)))
		{
			return false;
		}
		OutNext = Beat->Next;
		return true;
	}
	if (!Beat->Choices.IsValidIndex(ChoiceIndex) || !Beat->Next.IsNone())
	{
		return false;
	}
	const FName Target = Beat->Choices[ChoiceIndex].Target;
	if (Target.IsNone() || !Beats.Contains(Target))
	{
		return false;
	}
	OutNext = Target;
	return true;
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
