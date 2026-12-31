#include "AdventurePlayerComponent.h"

#include "AdventureDialogueWidget.h"
#include "GameFramework/PlayerController.h"
#include "LevelSequencePlayer.h"

namespace
{
	bool CanPlayCue(const FAdventureBeat& Beat, const ULevelSequencePlayer* SequencePlayer)
	{
		if (Beat.Cue == EAdventureCue::None)
		{
			return true;
		}
		if (!IsValid(SequencePlayer) || !SequencePlayer->GetSequence() ||
			(!Beat.Shot.IsNull() && Beat.Shot.Get() != SequencePlayer->GetSequence()))
		{
			return false;
		}
		const FFrameTime Frame(FFrameNumber(Beat.SequenceFrame));
		return Frame >= SequencePlayer->GetStartTime().Time && Frame < SequencePlayer->GetEndTime().Time;
	}
}

bool UAdventurePlayerComponent::ShowDialogue(APlayerController* Controller, UAdventureChapter* Chapter,
	ULevelSequencePlayer* SequencePlayer, FName StartAt)
{
	TArray<FText> Errors;
	if (!IsValid(Controller) || !Controller->IsLocalController() || !IsValid(Chapter) || !Chapter->ValidateChapter(Errors))
	{
		return false;
	}
	const FName Entry = StartAt.IsNone() ? Chapter->Entry : StartAt;
	if (!Chapter->Beats.Contains(Entry))
	{
		return false;
	}
	if (!DialogueClass || DialogueClass->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOG(LogTemp, Warning, TEXT("Adventure: assign a concrete DialogueClass on %s."), *GetPathName());
		return false;
	}
	int32 MaxChoices = 0;
	for (const auto& Pair : Chapter->Beats)
	{
		MaxChoices = FMath::Max(MaxChoices, Pair.Value.Choices.Num());
		if (!CanPlayCue(Pair.Value, SequencePlayer))
		{
			UE_LOG(LogTemp, Warning, TEXT("Check the sequence player and frame for beat %s."), *Pair.Key.ToString());
			return false;
		}
	}

	UAdventureDialogueWidget* NewPanel = CreateWidget<UAdventureDialogueWidget>(Controller, DialogueClass);
	if (!NewPanel || !NewPanel->Prepare(MaxChoices) || !NewPanel->AddToPlayerScreen(DialogueZOrder))
	{
		return false;
	}

	CloseDialogue();
	bRestoreCursor = bShowMouseCursorDuringDialogue;
	if (bRestoreCursor)
	{
		bPreviousCursor = Controller->bShowMouseCursor;
		Controller->SetShowMouseCursor(true);
	}
	Panel = NewPanel;
	Player = SequencePlayer;
	ActiveChapter = Chapter;
	Enter(Entry);
	return true;
}

bool UAdventurePlayerComponent::ShowLine(APlayerController* Controller, const FAdventureBeat& Line, ULevelSequencePlayer* SequencePlayer)
{
	UAdventureChapter* Single = NewObject<UAdventureChapter>(this, NAME_None, RF_Transient);
	Single->Beats.Add(Single->Entry, Line);
	return ShowDialogue(Controller, Single, SequencePlayer);
}

void UAdventurePlayerComponent::CloseDialogue()
{
	if (Panel)
	{
		if (APlayerController* Controller = Panel->GetOwningPlayer(); bRestoreCursor && Controller)
		{
			Controller->SetShowMouseCursor(bPreviousCursor);
		}
		bRestoreCursor = false;
		Panel->Session.Reset();
		Panel->RemoveFromParent();
		Panel = nullptr;
	}
	CurrentBeat = NAME_None;
	ActiveChapter = nullptr;
	Player = nullptr;
}

void UAdventurePlayerComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseDialogue();
	Super::EndPlay(Reason);
}

bool UAdventurePlayerComponent::StartChapter(UAdventureChapter* Chapter)
{
	TArray<FText> Errors;
	if (!IsValid(Chapter) || !Chapter->ValidateChapter(Errors))
	{
		return false;
	}
	CloseDialogue();
	ActiveChapter = Chapter;
	Enter(Chapter->Entry);
	return true;
}

bool UAdventurePlayerComponent::GetCurrentBeat(FAdventureBeat& OutBeat) const
{
	const FAdventureBeat* Beat = ActiveChapter ? ActiveChapter->Beats.Find(CurrentBeat) : nullptr;
	OutBeat = Beat ? *Beat : FAdventureBeat();
	return Beat != nullptr;
}

bool UAdventurePlayerComponent::Advance()
{
	return Step(INDEX_NONE);
}

bool UAdventurePlayerComponent::Choose(int32 ChoiceIndex)
{
	return ChoiceIndex >= 0 && Step(ChoiceIndex);
}

bool UAdventurePlayerComponent::Step(int32 ChoiceIndex)
{
	FName Next;
	if (!ActiveChapter || !ActiveChapter->ResolveNext(CurrentBeat, ChoiceIndex, Next))
	{
		return false;
	}
	if (Panel && !Next.IsNone() && !CanPlayCue(ActiveChapter->Beats.FindChecked(Next), Player))
	{
		return false;
	}
	Enter(Next);
	return true;
}

void UAdventurePlayerComponent::Enter(FName Id)
{
	if (Id.IsNone())
	{
		CloseDialogue();
		OnFinished.Broadcast();
		return;
	}
	CurrentBeat = Id;
	const FAdventureBeat Beat = ActiveChapter->Beats.FindChecked(Id);
	if (Panel)
	{
		if (Beat.Cue != EAdventureCue::None)
		{
			Player->Pause();
			const FFrameTime Frame(FFrameNumber(Beat.SequenceFrame));
			Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(Frame, EUpdatePositionMethod::Jump));
			if (Beat.Cue == EAdventureCue::PlayFromFrame)
			{
				Player->Play();
			}
		}
		Panel->Present(this, Beat);
	}
	OnBeatChanged.Broadcast(Id, Beat);
}
