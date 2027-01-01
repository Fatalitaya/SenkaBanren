#pragma once

#include "Engine/LocalPlayer.h"
#include "GameFramework/GameMode.h"
#include "GameFramework/PlayerController.h"
#include "AdventureSaveSubsystem.h"
#include "AdventureGameMode.generated.h"

class UAdventureMenuWidget;
class UAdventureControlWidget;
class UPanelWidget;
class UInputMappingContext;
class UInputAction;

UENUM(BlueprintType)
enum class EAdventureScreen : uint8 { Title, Play, Pause, Save, Load, Routes, History, Settings, Prompt, Video, SetupDisplay, SetupQuality, Restart, SetupAspect, Snapshots };

UCLASS()
class ADVENTURETOOLKIT_API UAdventureLocalPlayer : public ULocalPlayer
{
	GENERATED_BODY()

public:
	virtual bool GetProjectionData(FViewport* Viewport, FSceneViewProjectionData& ProjectionData, int32 StereoViewIndex = INDEX_NONE) const override;

protected:
	virtual void GetViewPoint(FMinimalViewInfo& OutViewInfo) const override;
};

UCLASS(Blueprintable)
class ADVENTURETOOLKIT_API AAdventurePlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	AAdventurePlayerController();
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type Reason) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|UI")
	TSubclassOf<UAdventureMenuWidget> MenuClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|UI")
	int32 MenuZOrder = 50;

	UFUNCTION(BlueprintCallable, Category="Adventure|UI")
	void Back();

	UFUNCTION(BlueprintPure, Category="Adventure|UI")
	EAdventureScreen GetScreen() const { return Screen; }

private:
	friend class FAdventureJourney;
	friend class FAdventureRendererTest;
	UPROPERTY() TObjectPtr<UAdventureSaveSubsystem> Library;
	UPROPERTY() TObjectPtr<UAdventurePlayerComponent> Story;
	UPROPERTY() TObjectPtr<UAdventureMenuWidget> Menu;
	UPROPERTY() TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY() TArray<TObjectPtr<UInputAction>> Actions;
	UPROPERTY() TArray<TObjectPtr<UAdventureControlWidget>> Items;
	EAdventureScreen Screen = EAdventureScreen::Title;
	EAdventureScreen Origin = EAdventureScreen::Title;
	TOptional<EAdventureScreen> PreviewReturn;
	void ReturnFromPreview();
	EAdventureScreen Previous = EAdventureScreen::Title;
	EAdventureRecordType Category = EAdventureRecordType::Manual;
	int32 Page = 0;
	int32 Tab = 0;
	int32 Selected = 0;
	int32 PromptSelection = 0;
	float PromptScroll = 0;
	int32 Listening = INDEX_NONE;
	bool bHidden = false;
	bool bReturnAfterSave = false;
	bool bHold = false;
	bool bSkip = false;
	bool bLastAuto = false;
	bool bLastSkip = false;
	bool bRefreshSlots = false;
	FString Prompt;
	TFunction<void()> Proceed;
	double HideNoticeAt = 0;
	FAdventureSettings Draft;
	TArray<FIntPoint> Resolutions;
	UFUNCTION() void BindKeys();
	void Press(EAdventureKey Key);
	void ReleaseHold();
	void ToggleFullscreen();
	void HideUI();
	void Open(EAdventureScreen Target);
	void Draw(bool bKeepFocus = false);
	void Highlight();
	void Navigate(int32 Direction, bool bHorizontal = false);
	void RevealRoute(UAdventureControlWidget* Row);
	int32 RouteNeighbor(int32 Direction, bool bHorizontal) const;
	void DismissPrompt();
	void Toast(const FString& Text);
	void Ask(const FString& Text,TFunction<void()> Action);
	void Confirm();
	void ReturnToTitle();
	void DrawHome();
	bool IsSettingUp() const;
	void DrawSetup();
	void DrawBar();
	void DrawSlots();
	FName RouteChapter;
	FName SnapshotNode;
	void DrawSnapshots();
	void PromptReplay(int32 Index);
	void DrawRoutes(bool bKeepFocus);
	FString KeyName(EAdventureKey Key) const;
	void DrawSettings();
	void DrawVideo();
	void DrawAudio();
	void ApplyDraft();
	void FinishSettings();
	void RestartGame();
	UAdventureControlWidget* Add(UPanelWidget* Box, const FString& Label, TFunction<void()> Action, const FString& Description = FString());
	void Secondary(UAdventureControlWidget* Row,const FString& Text,TFunction<void()> Action);
	void Setting(const FString& Label,const FString& Value,TFunction<void(int32)> Change);
	UFUNCTION() void History();
	UFUNCTION() void EndStory();
	UFUNCTION() void Saved(EAdventureRecordType Type,int32 Index,bool bSuccess);
};

UCLASS(Blueprintable)
class ADVENTURETOOLKIT_API AAdventureGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AAdventureGameMode();
};
