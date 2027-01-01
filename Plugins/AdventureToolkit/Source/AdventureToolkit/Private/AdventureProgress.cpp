#include "AdventureSaveSubsystem.h"
#include "AdventureGameInstance.h"
#include "AdventureStorySubsystem.h"
#include "AdventureSaveCodec.h"
#include "LevelSequence.h"
#include "MovieScene.h"

namespace
{
	template<class T>
	T* LoadWithBackup(const FString& Name)
	{
		if (auto* Object = AdventureSave::Decode<T>(Name)) return Object;
		return AdventureSave::Decode<T>(Name + TEXT("_Backup"));
	}

	template<class T>
	bool SaveWithBackup(T* Object, const FString& Name)
	{
		if (UGameplayStatics::DoesSaveGameExist(Name, 0))
		{
			// Never replace a damaged original unless its exact bytes are safe elsewhere.
			TArray<uint8> Bytes;
			if (!UGameplayStatics::LoadDataFromSlot(Bytes, Name, 0)) return false;
			const FString Copy = AdventureSave::DecodeBytes<T>(Bytes)
				? Name + TEXT("_Backup") : Name + TEXT("_Corrupt_") + FGuid::NewGuid().ToString();
			if (!UGameplayStatics::SaveDataToSlot(Bytes, Copy, 0)) return false;
		}
		return AdventureSave::SaveProfile(Object, Name);
	}

	void AddDefaults(TMap<FName,int32>& Values, const TMap<FName,int32>& Defaults)
	{
		for (const auto& Pair : Defaults) Values.FindOrAdd(Pair.Key, Pair.Value);
	}

	// V1 recorded targets and, in later builds, the unfiltered option index.
	// Only infer an option when its destination uniquely identifies it.
	const FAdventureChoice* UniqueChoice(const FAdventureBeat& Beat, FName Target)
	{
		const FAdventureChoice* Result = nullptr;
		for (const auto& Choice : Beat.Choices)
		{
			if (Choice.Target != Target) continue;
			if (Result || Choice.ChoiceId.IsNone()) return nullptr;
			Result = &Choice;
		}
		return Result;
	}

	void UpgradeEdges(TArray<FAdventureRouteStep>& Edges, const UAdventureChapter& Book)
	{
		Edges.RemoveAll([&](FAdventureRouteStep& Edge)
		{
			const auto* Beat = Book.Beats.Find(Edge.From);
			if (!Beat || !Book.Beats.Contains(Edge.To)) return true;
			if (Beat->Choices.IsEmpty()) return Edge.ChoiceIndex != INDEX_NONE;
			const auto* Choice = UniqueChoice(*Beat, Edge.To);
			if (!Choice) return true;
			Edge.ChoiceId = Choice->ChoiceId;
			return false;
		});
	}

	void UpgradeRun(FAdventureState& State, const UAdventureChapter& Book)
	{
		State.RunId = FGuid::NewGuid();
		State.Visits.Add(State.Node, 1);
		UpgradeEdges(State.Traversed, Book);
		for (const FName Target : State.Decisions)
		{
			const FAdventureChoice* Match = nullptr;
			FName From;
			for (const auto& Pair : Book.Beats)
			{
				if (const auto* Choice = UniqueChoice(Pair.Value, Target))
				{
					if (Match) { Match = nullptr; break; }
					From = Pair.Key;
					Match = Choice;
				}
			}
			if (!Match) continue;
			const int32 Visit = ++State.Visits.FindOrAdd(From);
			State.DecisionHistory.Add({{State.Chapter, From}, Match->ChoiceId, {State.Chapter, Target}, Visit});
			State.Traversed.AddUnique({From, Target, INDEX_NONE, Match->ChoiceId});
		}
		// Reconstruct the new character and world effects without replaying dialogue.
		if (State.Chapter == TEXT("LastLight"))
		{
			const int32 Power = State.Variables.FindRef("Power");
			const auto* Fork = Book.Beats.Find("Choice");
			if (Fork && (Power == 1 || Power == 2))
			{
				if (const auto* Choice = UniqueChoice(*Fork, Power == 1 ? FName("Ignite") : FName("Stay")))
				{
					FAdventureRunState Effects;
					FAdventureStorySession::ApplyChoice(Effects, *Choice);
					State.World = Effects.World;
					State.Characters = Effects.Characters;
				}
			}
		}
	}
}

bool UAdventureSaveSubsystem::Compatible(FAdventureState& State, int32 Version) const
{
	if (Version != 1 && Version != 2) return false;
	if (Version == 1 && (State.Chapter.IsNone() || State.Chapter == TEXT("DA_LastLight"))) State.Chapter = "LastLight";
	const auto* Book = Journey->Book(State.Chapter);
	if (!Book || !Book->Beats.Contains(State.Node) || !FMath::IsFinite(State.PlaySeconds) ||
		State.PlaySeconds < 0 || State.History.Num() > FAdventureStorySession::MaxHistory) return false;
	if (Version == 1) UpgradeRun(State, *Book);
	if (!State.RunId.IsValid() || State.Visits.FindRef(State.Node) < 1) return false;

	auto Defaults = Book->InitialVariables;
	if (Game->Campaign) Defaults.Append(Game->Campaign->Variables);
	for (const auto& Pair : State.Variables) if (!Defaults.Contains(Pair.Key)) return false;
	AddDefaults(State.Variables, Defaults);
	AddDefaults(State.ChapterVariables, Book->ChapterVariables);
	AddDefaults(State.SceneVariables, Book->SceneVariables);

	ULevelSequence* Film = Game->Sequence;
	if (Game->Campaign)
	{
		const auto* Scene = Journey->Scene(State.Chapter, State.Scene);
		if (!Scene || Scene->Map.IsNull() || !FPackageName::DoesPackageExist(Scene->Map.ToSoftObjectPath().GetLongPackageName())) return false;
		State.Scene = Scene->SceneId;
		if (State.ShotId.IsNone()) State.ShotId = Scene->DefaultShot;
		if (!State.ShotId.IsNone() && !Scene->Shots.Contains(State.ShotId)) return false;
		Film = Scene->Shots.FindRef(State.ShotId).LoadSynchronous();
		if (!State.ShotId.IsNone() && !Film) return false;
	}
	else State.Scene = State.Chapter;
	if (!Film) return !State.bHasSequence;
	const auto* Movie = Film->GetMovieScene();
	if (!Movie || !State.bHasSequence || !FMath::IsFinite(State.Frame)) return false;
	const auto Range = Movie->GetPlaybackRange();
	const auto Rate = Movie->GetDisplayRate();
	const auto Tick = Movie->GetTickResolution();
	return State.Frame >= FFrameRate::TransformTime(Range.GetLowerBoundValue(),Tick,Rate).AsDecimal() &&
		State.Frame < FFrameRate::TransformTime(Range.GetUpperBoundValue(),Tick,Rate).AsDecimal();
}

void UAdventureSaveSubsystem::LoadProfiles()
{
	Progress = LoadWithBackup<UAdventureProgress>(ProfileName);
	Archive = LoadWithBackup<UAdventureSnapshots>(SnapshotName);
	if (!Archive) Archive = NewObject<UAdventureSnapshots>(this);
	if (!Progress)
	{
		Progress = NewObject<UAdventureProgress>(this);
		Progress->Version = 2;
	}
	Archive->Checkpoints.RemoveAll([this](FAdventureCheckpoint& Point)
	{
		auto& State = Point.Snapshot;
		return !Compatible(State, Archive->Version) || Point.Node.ChapterId != State.Chapter ||
			Point.Node.BeatId != State.Node || Point.RunId != State.RunId || Point.Visit != State.Visits.FindRef(State.Node);
	});
	if (Progress->Version == 1)
	{
		if (const auto* First = Journey->FirstChapter())
		{
			auto& Data = Progress->Chapters.FindOrAdd(First->GetChapterId());
			Data = {Progress->Read, Progress->Seen, Progress->Traversed, Progress->Endings};
			UpgradeEdges(Data.Traversed, *First);
			for (auto& Pair : Progress->Routes)
			{
				auto& State = Pair.Value;
				if (State.Node != Pair.Key || !Compatible(State, 1)) continue;
				AddCheckpoint(State);
				for (const auto& Step : State.Traversed) Data.Traversed.AddUnique(Step);
			}
			Progress->Version = 2;
			ScheduleFlush(true);
		}
	}
}

void UAdventureSaveSubsystem::SelectChapter(UAdventureChapter* Book)
{
	Chapter = Book;
	Story = nullptr;
	if (Book) PopulateView(*Progress, Book->GetChapterId());
}

void UAdventureSaveSubsystem::PopulateView(UAdventureProgress& View, FName ChapterId) const
{
	const auto& Data = Progress->Chapters.FindRef(ChapterId);
	View.Read = Data.Read;
	View.Seen = Data.Seen;
	View.Endings = Data.Endings;
	View.Traversed = Data.Traversed;
	View.Routes.Reset();
	for (const auto& Point : Archive->Checkpoints)
		if (Point.Node.ChapterId == ChapterId) View.Routes.Add(Point.Node.BeatId, Point.Snapshot);
}

void UAdventureSaveSubsystem::AddCheckpoint(const FAdventureState& State)
{
	const int32 Visit = State.Visits.FindRef(State.Node);
	const FAdventureNodeRef Node{State.Chapter, State.Node};
	Archive->Checkpoints.RemoveAll([&](const FAdventureCheckpoint& Point)
	{
		return Point.RunId == State.RunId && Point.Node == Node && Point.Visit == Visit;
	});
	Archive->Checkpoints.Add({State.RunId, Node, Visit, State});
}

TArray<int32> UAdventureSaveSubsystem::SnapshotsFor(FName ChapterId, FName Node) const
{
	TArray<int32> Result;
	for (int32 I = Archive->Checkpoints.Num()-1; I >= 0; --I)
		if (Archive->Checkpoints[I].Node == FAdventureNodeRef{ChapterId, Node}) Result.Add(I);
	Result.StableSort([this](int32 A, int32 B)
	{
		return Archive->Checkpoints[A].RunId == Journey->RunId() && Archive->Checkpoints[B].RunId != Journey->RunId();
	});
	return Result;
}

void UAdventureSaveSubsystem::ScheduleFlush(bool bSnapshots)
{
	bDirtyProgress = true;
	bDirtySnapshots |= bSnapshots;
	if (FlushTimer.IsValid()) return;
	FlushTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		FlushTimer.Reset();
		FlushProfiles();
		return false;
	}), .35f);
}

void UAdventureSaveSubsystem::FlushProfiles()
{
	if (bDirtySnapshots)
	{
		bDirtySnapshots = !SaveWithBackup(Archive.Get(), SnapshotName);
		if (bDirtySnapshots) { Notice = TEXT("检查点保存失败"); return; }
	}
	if (bDirtyProgress)
	{
		auto* Profile = NewObject<UAdventureProgress>(this);
		Profile->Version = 2;
		Profile->Chapters = Progress->Chapters;
		bDirtyProgress = !SaveWithBackup(Profile, ProfileName);
		if (bDirtyProgress) Notice = TEXT("路线进度保存失败");
	}
}
