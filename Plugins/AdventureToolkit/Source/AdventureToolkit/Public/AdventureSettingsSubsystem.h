#pragma once

#include "AdventureSettings.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AdventureSettingsSubsystem.generated.h"

UCLASS()
class ADVENTURETOOLKIT_API UAdventureSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	void Load(class UAdventureSaveSubsystem* InLibrary);
	bool ApplyRendererFallback();
	bool ApplySettings(const FAdventureSettings& Values);
	void ConfirmDisplay(bool bKeep);
	int32 SecondsLeft() const;
	FAdventureSettings Defaults() const;
	void Mix(const FAdventureSettings& Values, int32 Preview = INDEX_NONE);
	void StopPreview();
	bool HasPreferences() const { return bHasPreferences; }
	bool IsRestartPending() const { return bRestartPending; }
	bool IsLumenUnavailable() const { return bLumenUnavailable; }

private:
	UPROPERTY() TObjectPtr<class UAdventureGameInstance> Game;
	UPROPERTY() TObjectPtr<class UAdventureSaveSubsystem> Library;
	UPROPERTY() TObjectPtr<class UAudioComponent> Sample;
	FAdventureSettings Proposed;
	double Deadline = 0;
	bool bHasPreferences = false;
	bool bRestartPending = false;
	bool bLumenUnavailable = false;
	bool bMixActive = false;
	void Commit(const FAdventureSettings& Values);
	FTSTicker::FDelegateHandle DisplayTimer;
};
