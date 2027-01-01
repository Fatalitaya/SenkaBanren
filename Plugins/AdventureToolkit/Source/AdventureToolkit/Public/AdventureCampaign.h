#pragma once

#include "AdventureChapter.h"
#include "AdventureCampaign.generated.h"

UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureSceneDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SceneId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Entry;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UWorld> Map;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TMap<FName,TSoftObjectPtr<ULevelSequence>> Shots;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName DefaultShot;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TObjectPtr<UAdventureCharacter>> CastMembers;
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureChapterEntry
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ChapterId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAdventureChapter> Chapter;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TObjectPtr<UAdventureSceneDefinition>> Scenes;

	UAdventureSceneDefinition* Scene(FName Id = NAME_None) const
	{
		for (const auto& Item : Scenes) if (Item && (Id.IsNone() || Item->SceneId == Id)) return Item;
		return nullptr;
	}
};

UCLASS(BlueprintType)
class ADVENTURETOOLKIT_API UAdventureCampaign : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FAdventureChapterEntry> Chapters;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TMap<FName,int32> Variables;

	int32 IndexOf(FName Id) const
	{
		return Chapters.IndexOfByPredicate([Id](const auto& Item) { return Item.ChapterId == Id; });
	}
	const FAdventureChapterEntry* Find(FName Id) const
	{
		const int32 Index = IndexOf(Id);
		return Chapters.IsValidIndex(Index) ? &Chapters[Index] : nullptr;
	}
};
