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
	return Open(Controller, Chapter, SequencePlayer, StartAt, nullptr);
}

UAdventurePlayerComponent::UAdventurePlayerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

bool UAdventurePlayerComponent::Open(APlayerController* Controller, UAdventureChapter* Chapter,
	ULevelSequencePlayer* SequencePlayer, FName StartAt, const FAdventureState* Restore)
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
	Panel->Style(FontFactor, Alpha);
	Progress.Variables = Chapter->InitialVariables;
	Enter(Entry, Restore);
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
	Progress = {};
	bReadingPaused = bResumeSequence = bAutoRead = bFastForward = bLineComplete = false;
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
	Progress.Variables = Chapter->InitialVariables;
	Enter(Chapter->Entry);
	return true;
}

bool UAdventurePlayerComponent::GetCurrentBeat(FAdventureBeat& OutBeat) const
{
	OutBeat = ActiveChapter ? ActiveChapter->Evaluate(CurrentBeat, Progress.Variables) : FAdventureBeat();
	return ActiveChapter && ActiveChapter->Beats.Contains(CurrentBeat);
}

FAdventureState UAdventurePlayerComponent::ExportState() const
{
	FAdventureState Result = Progress;
	if (Player)
	{
		Result.bHasSequence = true;
		Result.Frame = Player->GetCurrentTime().Time.AsDecimal();
		Result.bPlaying = bReadingPaused ? bResumeSequence : Player->IsPlaying();
	}
	return Result;
}

bool UAdventurePlayerComponent::RestoreNode(APlayerController* Controller, UAdventureChapter* Chapter,
	ULevelSequencePlayer* SequencePlayer, const FAdventureState& State)
{
	if (!Chapter || State.Chapter != Chapter->GetChapterId() || !Chapter->Beats.Contains(State.Node) ||
		State.Variables.Num() != Chapter->InitialVariables.Num() || !Chapter->ValidVariables(State.Variables) ||
		State.bHasSequence != (SequencePlayer != nullptr) ||
		(SequencePlayer && (!FMath::IsFinite(State.Frame) || State.Frame < SequencePlayer->GetStartTime().Time.AsDecimal()
			|| State.Frame >= SequencePlayer->GetEndTime().Time.AsDecimal()))) return false;
	if (Controller) return Open(Controller, Chapter, SequencePlayer, State.Node, &State);
	TArray<FText> Errors;
	if (SequencePlayer || !Chapter->ValidateChapter(Errors)) return false;
	CloseDialogue();
	ActiveChapter = Chapter;
	Enter(State.Node, &State);
	return true;
}

void UAdventurePlayerComponent::SetReadingPaused(bool bPause)
{
	if (bReadingPaused == bPause) return;
	bReadingPaused = bPause;
	if (Player)
	{
		if (bPause)
		{
			bResumeSequence = Player->IsPlaying();
			if (bResumeSequence) Player->Pause();
		}
		else if (bResumeSequence) Player->Play();
	}
}

void UAdventurePlayerComponent::ConfigureReading(float CharactersPerSecond, float Delay, bool bOnlyRead, float FontScale, float Opacity)
{
	Speed = FMath::Max(0.f, CharactersPerSecond);
	AutoDelay = FMath::Max(0.f, Delay);
	bReadOnly = bOnlyRead;
	FontFactor = FMath::Clamp(FontScale, .8f, 1.5f);
	Alpha = FMath::Clamp(Opacity, 0.f, 1.f);
	if (Panel) Panel->Style(FontFactor, Alpha);
	if (ActiveChapter && !bLineComplete)
	{
		if (Speed == 0) Reveal(FullLine.Len());
		else Elapsed = Progress.VisibleCharacters / Speed;
	}
}

void UAdventurePlayerComponent::SetAutoRead(bool bEnable)
{
	bAutoRead = bEnable && ActiveChapter && ActiveChapter->Beats.FindChecked(CurrentBeat).Choices.IsEmpty();
	if (bAutoRead) bFastForward = false;
	if (bLineComplete) Elapsed = 0;
}

void UAdventurePlayerComponent::SetFastForward(bool bEnable)
{
	bFastForward = bEnable && ActiveChapter && ActiveChapter->Beats.FindChecked(CurrentBeat).Choices.IsEmpty()
		&& (!bReadOnly || bPreviouslyRead);
	if (bFastForward) bAutoRead = false;
}

void UAdventurePlayerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (!ActiveChapter || bReadingPaused) return;
	Progress.PlaySeconds += DeltaTime;
	Elapsed += DeltaTime;
	if (!bLineComplete)
	{
		const int32 Count = bFastForward ? FullLine.Len() : FMath::FloorToInt(Elapsed * Speed);
		if (Count > Progress.VisibleCharacters) Reveal(Count);
	}
	else if ((bAutoRead && Elapsed >= AutoDelay) || (bFastForward && Elapsed >= .1f))
	{
		Advance();
	}
}

void UAdventurePlayerComponent::Reveal(int32 Count)
{
	Progress.VisibleCharacters = FMath::Clamp(Count, 0, FullLine.Len());
	bLineComplete = Progress.VisibleCharacters == FullLine.Len();
	if (Panel) Panel->Reveal(FullLine.Left(Progress.VisibleCharacters), bLineComplete);
	if (bLineComplete)
	{
		Elapsed = 0;
		ReadNodes.Add(CurrentBeat);
		OnLineRead.Broadcast();
	}
}

bool UAdventurePlayerComponent::Advance()
{
	if (!ActiveChapter || bReadingPaused) return false;
	if (!bLineComplete)
	{
		Reveal(FullLine.Len());
		return true;
	}
	return Step(INDEX_NONE);
}

bool UAdventurePlayerComponent::Choose(int32 ChoiceIndex)
{
	return !bReadingPaused && bLineComplete && ChoiceIndex >= 0 && Step(ChoiceIndex);
}

bool UAdventurePlayerComponent::Step(int32 ChoiceIndex)
{
	FAdventureBeat Beat;
	if (!GetCurrentBeat(Beat)) return false;
	const bool bChoice = Beat.Choices.IsValidIndex(ChoiceIndex);
	if (!bChoice && (!Beat.Choices.IsEmpty() || ChoiceIndex != INDEX_NONE)) return false;
	const FName Next = bChoice ? Beat.Choices[ChoiceIndex].Target : Beat.Next;
	const FAdventureBeat* Target = ActiveChapter->Beats.Find(Next);
	if ((!Next.IsNone() && !Target) || (Panel && Target && !CanPlayCue(*Target, Player))) return false;
	if (Target)
	{
		const FAdventureRouteStep Edge{CurrentBeat, Next, bChoice ? Beat.Choices[ChoiceIndex].SourceIndex : INDEX_NONE};
		// Keep the latest transition at the back without growing saves on loops.
		Progress.Traversed.RemoveSingle(Edge);
		Progress.Traversed.Add(Edge);
	}
	if (bChoice)
	{
		Progress.Variables.Append(Beat.Choices[ChoiceIndex].Assignments);
		Progress.Decisions.Add(Next);
	}
	Enter(Next);
	return true;
}

void UAdventurePlayerComponent::Enter(FName Id, const FAdventureState* Restore)
{
	if (Id.IsNone())
	{
		CloseDialogue();
		OnFinished.Broadcast();
		return;
	}
	CurrentBeat = Id;
	if (Restore) Progress = *Restore;
	else
	{
		Progress.Chapter = ActiveChapter->GetChapterId();
		Progress.Node = Id;
		Progress.Variables.Append(ActiveChapter->Beats.FindChecked(Id).Assignments);
	}
	const FAdventureBeat Beat = ActiveChapter->Evaluate(Id, Progress.Variables);
	FullLine = Beat.Line.ToString();
	if (!Restore && HistoryLimit > 0)
	{
		const FString Speaker = Beat.SpeakerName().ToString();
		Progress.History.Add(Speaker.IsEmpty() ? FullLine : Speaker + TEXT("   ") + FullLine);
		if (Progress.History.Num() > HistoryLimit) Progress.History.RemoveAt(0, Progress.History.Num() - HistoryLimit);
	}
	if (Player && (Restore || Beat.Cue != EAdventureCue::None))
	{
		Player->Pause();
		const auto Frame = FFrameTime::FromDecimal(Restore ? Restore->Frame : Beat.SequenceFrame);
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(Frame, EUpdatePositionMethod::Jump));
		if (Restore ? Restore->bPlaying : Beat.Cue == EAdventureCue::PlayFromFrame) Player->Play();
	}
	bPreviouslyRead = ReadNodes.Contains(Id);
	if (bReadOnly && !bPreviouslyRead) bFastForward = false;
	if (!Beat.Choices.IsEmpty()) bAutoRead = bFastForward = false;
	Elapsed = 0;
	if (Panel) Panel->Present(this, Beat);
	Reveal(!Panel || Speed == 0 ? FullLine.Len() : Restore ? Restore->VisibleCharacters : 0);
	if (!bLineComplete) Elapsed = Progress.VisibleCharacters / Speed;
	if (!Restore) OnBeatChanged.Broadcast(Id, Beat);
}
