#pragma once

#include "Engine/GameInstance.h"
#include "AdventureGameInstance.generated.h"

class UAdventureChapter;
class ULevelSequence;
class USoundBase;
class USoundMix;
class USoundClass;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FAdventureLoadingEvent);

UENUM(BlueprintType)
enum class EAdventureAudioBus : uint8 { Master, Music, Voice, Effects, Ambience, Interface };

/** Set project assets in the defaults of a Game Instance Blueprint. Maps stay soft to avoid world dependencies. */
UCLASS(Blueprintable)
class ADVENTURETOOLKIT_API UAdventureGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;
	virtual void Shutdown() override;

	/** Show the loading screen from PreLoadMap through the new viewport's first draw. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Loading")
	bool bAutoLoadingScreen = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Loading")
	FText LoadingText = NSLOCTEXT("AdventureToolkit", "Loading", "正在加载");

	/** Keep the screen open until EndLoading, including across automatic map loads. */
	UFUNCTION(BlueprintCallable, Category="Adventure|Loading")
	void BeginLoading();

	UFUNCTION(BlueprintCallable, Category="Adventure|Loading")
	void EndLoading();

	/** Logical loading state, also available when running without a window. */
	UFUNCTION(BlueprintPure, Category="Adventure|Loading")
	bool IsLoading() const { return bManualLoading || bMapLoading; }

	UPROPERTY(BlueprintAssignable, Category="Adventure|Loading")
	FAdventureLoadingEvent OnLoadingStarted;

	UPROPERTY(BlueprintAssignable, Category="Adventure|Loading")
	FAdventureLoadingEvent OnLoadingFinished;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Story")
	TSoftObjectPtr<UWorld> TitleMap;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Story")
	TSoftObjectPtr<UWorld> StoryMap;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Story")
	TObjectPtr<UAdventureChapter> Chapter;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Story")
	TObjectPtr<class UAdventureCampaign> Campaign;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Story")
	TObjectPtr<ULevelSequence> Sequence;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Audio")
	TObjectPtr<USoundBase> OpeningSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Audio")
	TObjectPtr<USoundBase> PreviewSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Audio")
	TObjectPtr<USoundMix> VolumeMix;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Audio")
	TMap<EAdventureAudioBus,TObjectPtr<USoundClass>> SoundClasses;

	/** Keep these storage names stable when renaming Blueprints or the project. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Saves")
	FString SlotPrefix = TEXT("Adventure");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Saves")
	FString PreferencesSlot = TEXT("Adventure_Settings");

private:
	bool bManualLoading = false;
	bool bMapLoading = false;
	TWeakObjectPtr<UGameViewportClient> PendingViewport;
	TSharedPtr<class SAdventureLoadingScreen> LoadingScreen;
	FDelegateHandle MovieFinishedHandle;

	void BeforeMapLoad(const FWorldContext& Context, const FString& MapName);
	void AfterMapLoad(UWorld* World);
	void FinishMapLoad();
	void SetLoading(bool& Request, bool bActive);
	void ShowLoadingScreen();
	void StopLoadingMovie();
	void OnLoadingMovieFinished();
};
