#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AdventureChapter.generated.h"

class ULevelSequence;
class UAnimMontage;

/** One asset per character. Emotion names are project-defined, e.g. Joy, Anger, Sorrow or Delight. */
UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureCharacter : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Character")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Character")
	FLinearColor NameColor = FLinearColor(0.98f, 0.74f, 0.35f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Character")
	TMap<FName, TSoftObjectPtr<UAnimMontage>> EmotionMontages;

	UFUNCTION(BlueprintPure, Category="Adventure")
	TSoftObjectPtr<UAnimMontage> GetEmotionMontage(FName Emotion) const;
};

UENUM(BlueprintType)
enum class EAdventureCue : uint8
{
	None,
	HoldFrame,
	PlayFromFrame
};

UENUM(BlueprintType)
enum class EAdventureComparison : uint8
{
	Equal, NotEqual, Less, AtLeast
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureCondition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FName Variable;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	EAdventureComparison Comparison = EAdventureComparison::Equal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	int32 Value = 0;

	bool Matches(const TMap<FName, int32>& Variables) const;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureBranch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FAdventureCondition Condition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FName Target;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureChoice
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FText Label;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FName Target;

	/** All conditions must pass. Keep at least one unconditional choice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	TArray<FAdventureCondition> Conditions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	TMap<FName, int32> Assignments;

	// Populated on evaluated copies only. Different choices may share one target.
	int32 SourceIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureBeat
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	TObjectPtr<UAdventureCharacter> Character;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FName Emotion;

	/** Optional name override. Leave both name and character empty for narration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FText Speaker;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story", meta=(MultiLine=true))
	FText Line;

	/** Optional expected sequence for the supplied player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Shot")
	TSoftObjectPtr<ULevelSequence> Shot;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Shot")
	EAdventureCue Cue = EAdventureCue::None;

	/** Absolute display frame, including any non-zero playback range start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Shot", meta=(EditCondition="Cue != EAdventureCue::None"))
	int32 SequenceFrame = 0;

	FText SpeakerName() const;

	/** Linear destination. Leave both Next and Choices empty to end the story. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FName Next;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story", meta=(TitleProperty="Label"))
	TArray<FAdventureChoice> Choices;

	/** First matching target wins. Next is the fallback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	TArray<FAdventureBranch> Branches;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	TMap<FName, int32> Assignments;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	bool bCheckpoint = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Story")
	FText RouteTitle;

	bool IsEnding() const { return Next.IsNone() && Choices.IsEmpty() && Branches.IsEmpty(); }
	bool IsKey() const { return bCheckpoint || !Choices.IsEmpty() || IsEnding(); }
};

UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureChapter : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FText Title;

	/** Set explicitly to keep saves valid across asset renames. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FName ChapterId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	TMap<FName, int32> InitialVariables;

	UFUNCTION(BlueprintPure, Category="Adventure")
	FName GetChapterId() const { return ChapterId.IsNone() ? GetFName() : ChapterId; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	FName Entry = TEXT("Start");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Story")
	TMap<FName, FAdventureBeat> Beats;

	UFUNCTION(BlueprintPure, Category="Adventure")
	TArray<FName> GetBeatsForCharacter(const UAdventureCharacter* Character) const;

	UFUNCTION(BlueprintCallable, Category="Adventure")
	bool ValidateChapter(TArray<FText>& OutErrors) const;

	/** INDEX_NONE advances a linear beat. A successful empty result means the story ended. */
	bool ResolveNext(FName From, int32 ChoiceIndex, FName& OutNext) const;
	FAdventureBeat Evaluate(FName Id, const TMap<FName, int32>& Variables) const;
	bool ValidVariables(const TMap<FName, int32>& Values) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
