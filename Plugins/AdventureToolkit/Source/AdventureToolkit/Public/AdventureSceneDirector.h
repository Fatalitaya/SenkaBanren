#pragma once

#include "AdventureCampaign.h"
#include "AdventureStorySession.h"
#include "GameFramework/Actor.h"
#include "AdventureSceneDirector.generated.h"

enum class EAdventurePlayback { Play, Skip, Restore };

UCLASS()
class ADVENTURETOOLKIT_API AAdventureSceneDirector : public AActor
{
	GENERATED_BODY()
public:
	AAdventureSceneDirector();
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly) TObjectPtr<UAdventureSceneDefinition> Definition;
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly) TObjectPtr<AActor> DialogueOwner;
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly) TMap<FName,TObjectPtr<AActor>> Characters;
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly) TMap<FName,TObjectPtr<AActor>> Objects;

	virtual void PostInitializeComponents() override;
	bool Supports(const FAdventureBeat& Beat) const;
	class ULevelSequencePlayer* SelectShot(FName Id);
	ULevelSequencePlayer* Present(const FAdventureBeat& Beat, FAdventureState& State, EAdventurePlayback Mode);
	void PauseCharacters(bool bPause);
	void Capture(FAdventureState& State) const;

private:
	UPROPERTY(Transient) TObjectPtr<ULevelSequencePlayer> Active;
	UPROPERTY(Transient) TObjectPtr<class ALevelSequenceActor> SequenceActor;
	TMap<FName,FRotator> Rest;
	TSet<FName> Paused;
	void Pose(const UAdventureCharacter& Person, const FAdventureState& State, EAdventurePlayback Mode);
};
