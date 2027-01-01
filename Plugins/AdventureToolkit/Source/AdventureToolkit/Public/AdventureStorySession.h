#pragma once

#include "AdventureChapter.h"
#include "AdventureStorySession.generated.h"

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureNodeRef
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName ChapterId;
	UPROPERTY(BlueprintReadOnly) FName BeatId;
	bool operator==(const FAdventureNodeRef&) const = default;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureDecision
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FAdventureNodeRef Source;
	UPROPERTY(BlueprintReadOnly) FName ChoiceId;
	UPROPERTY(BlueprintReadOnly) FAdventureNodeRef Target;
	UPROPERTY(BlueprintReadOnly) int32 Visit = 0;
};

/** One discovered edge. ChoiceIndex is the authored index, before condition filtering. */
USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureRouteStep
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName From;
	UPROPERTY(BlueprintReadOnly) FName To;
	UPROPERTY(BlueprintReadOnly) int32 ChoiceIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly) FName ChoiceId;

	bool operator==(const FAdventureRouteStep& Other) const
	{
		return From == Other.From && To == Other.To && ChoiceId == Other.ChoiceId &&
			(!ChoiceId.IsNone() || ChoiceIndex == Other.ChoiceIndex);
	}
	friend uint32 GetTypeHash(const FAdventureRouteStep& Step)
	{
		return HashCombineFast(HashCombineFast(GetTypeHash(Step.From), GetTypeHash(Step.To)), Step.ChoiceId.IsNone() ? GetTypeHash(Step.ChoiceIndex) : GetTypeHash(Step.ChoiceId));
	}
};

USTRUCT()
struct FAdventureChapterTrail
{
	GENERATED_BODY()
	UPROPERTY() TArray<FAdventureRouteStep> Steps;
	UPROPERTY() TMap<FName,int32> Visits;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureRunState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName Chapter;
	UPROPERTY(BlueprintReadOnly) FName Node;
	UPROPERTY(BlueprintReadOnly) TMap<FName, int32> Variables;
	UPROPERTY(BlueprintReadOnly) TArray<FName> Decisions;
	UPROPERTY(BlueprintReadOnly) TArray<FAdventureRouteStep> Traversed;
	UPROPERTY(BlueprintReadOnly) TArray<FString> History;
	UPROPERTY(BlueprintReadOnly) FGuid RunId;
	UPROPERTY(BlueprintReadOnly) FName Scene;
	UPROPERTY(BlueprintReadOnly) TArray<FAdventureDecision> DecisionHistory;
	UPROPERTY() TMap<FName,FAdventureChapterTrail> PreviousTrails;
	UPROPERTY(BlueprintReadOnly) TMap<FName,int32> Visits;
	UPROPERTY(BlueprintReadOnly) TMap<FName,int32> ChapterVariables;
	UPROPERTY(BlueprintReadOnly) TMap<FName,int32> SceneVariables;
	UPROPERTY(BlueprintReadOnly) TMap<FName,FAdventureCharacterState> Characters;
	UPROPERTY(BlueprintReadOnly) TMap<FName,int32> World;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureState : public FAdventureRunState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName ShotId;
	UPROPERTY(BlueprintReadOnly) TMap<FName,float> AnimationTimes;
	UPROPERTY(BlueprintReadOnly) double Frame = 0;
	UPROPERTY(BlueprintReadOnly) bool bHasSequence = false;
	UPROPERTY(BlueprintReadOnly) bool bPlaying = false;
	UPROPERTY(BlueprintReadOnly) int32 VisibleCharacters = 0;
	UPROPERTY(BlueprintReadOnly) double PlaySeconds = 0;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureCheckpoint
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGuid RunId;
	UPROPERTY(BlueprintReadOnly) FAdventureNodeRef Node;
	UPROPERTY(BlueprintReadOnly) int32 Visit = 0;
	UPROPERTY(BlueprintReadOnly) FAdventureState Snapshot;
};

/** Data-only execution shared by preview, dialogue and tests. */
struct ADVENTURETOOLKIT_API FAdventureStorySession
{
	static constexpr int32 MaxHistory = 500;
	static void Begin(FAdventureState& State, const UAdventureChapter& Book, FName Scene = NAME_None);
	static void Enter(FAdventureState& State, const UAdventureChapter& Book, FName Node, int32 HistoryLimit);
	static FAdventureBeat Evaluate(const UAdventureChapter& Book, const FAdventureRunState& State);
	static bool ResolveNext(const UAdventureChapter& Book, const FAdventureRunState& State, int32 Index,
		FName& Next, FAdventureChoice& Selected);
	static bool Step(const UAdventureChapter& Book, FAdventureRunState& State, int32 Index, FName& Next);
	static void ApplyChoice(FAdventureRunState& State, const FAdventureChoice& Choice);
};
