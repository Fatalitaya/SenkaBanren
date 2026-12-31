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
			if (Choice.Label.IsEmptyOrWhitespace() || Choice.Target.IsNone() || !Beats.Contains(Choice.Target))
			{
				OutErrors.Add(FText::Format(LOCTEXT("Choice", "Choice {1} on beat {0} needs a label and a valid target."), Id, Index + 1));
			}
		}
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
