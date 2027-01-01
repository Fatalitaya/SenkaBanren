#pragma once

#include "AdventureCampaign.h"
#include "AdventureStorySession.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AdventureStorySubsystem.generated.h"

class AAdventureSceneDirector;
class UAdventurePlayerComponent;
class ULevelSequencePlayer;

UCLASS()
class ADVENTURETOOLKIT_API UAdventureStorySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UAdventureChapter* FirstChapter() const;
	UAdventureChapter* Book(FName Id) const;
	UAdventureSceneDefinition* Scene(FName Chapter, FName Id) const;
	void Register(AAdventureSceneDirector* Director);
	void RegisterLegacy(UAdventurePlayerComponent* Player);
	UAdventurePlayerComponent* Bind(APlayerController* Controller);
	void NewGame();
	bool Travel(const FAdventureState& State, bool bTemporary);
	bool Start(APlayerController* Controller, UAdventurePlayerComponent* Player, ULevelSequencePlayer* Sequence, UAdventureChapter* Chapter);
	void Finish(const FAdventureState& State);
	void Title();
	void Promote(FGuid Id);
	bool IsReplaying() const { return bReplay; }
	FGuid RunId() const { return CurrentId; }
	UAdventureChapter* LoadingChapter() const;
private:
	UPROPERTY() TObjectPtr<class UAdventureGameInstance> Game;
	UPROPERTY() FAdventureState Pending;
	TWeakObjectPtr<AAdventureSceneDirector> Registered;
	TWeakObjectPtr<UAdventurePlayerComponent> Legacy;
	FGuid CurrentId;
	bool bReplay = false;
};
