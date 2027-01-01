#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "GameFramework/SaveGame.h"
#include "AdventureSettings.generated.h"

enum class EAdventureKey : uint8
{
	Click, Space, Accept, Back, Cancel, Wheel, History, Auto, Hold, RightHold, Skip,
	Hide, Middle, QuickSave, QuickLoad, Save, Load, Routes, Up, Down, Left, Right,
	Fullscreen, One, Two, Three, Four, Five, Six, Seven, Eight, Nine, Count
};

UENUM(BlueprintType)
enum class EAdventureAspectRatio : uint8
{
	Scope UMETA(DisplayName="2.39:1"),
	TwoToOne UMETA(DisplayName="2:1")
};

USTRUCT(BlueprintType)
struct ADVENTURETOOLKIT_API FAdventureSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") int32 Speed = 30;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") float AutoDelay = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") bool bReadOnly = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") int32 Font = 100;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") int32 Opacity = 85;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") TArray<int32> Volumes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") TArray<bool> Muted;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") TArray<FKey> Keys;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") bool bBlur = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Adventure") EAdventureAspectRatio SceneAspect = EAdventureAspectRatio::Scope;

	// The authoritative display and scalability settings live in GameUserSettings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) int32 Mode = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) FIntPoint Resolution = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) int32 Limit = 60;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) bool bVSync = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) int32 Scale = 80;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) bool bUseLumenRT = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Transient) TArray<int32> Quality;

	FAdventureSettings();
	float GetSceneAspectRatio() const { return SceneAspect == EAdventureAspectRatio::TwoToOne ? 2.f : 2.39f; }
	static FIntPoint InitialWindowSize(FIntPoint Desktop);
	void SetRenderPath(bool bHigh);
	bool NeedsRestart() const;
	static FString RestartArguments(const TCHAR* CommandLine);
	static bool SupportsLumen();
	static FString KeyLabel(int32 Index);
	bool Rebind(int32 Index, FKey Key);
	bool IsValid() const;
	void ReadVideo();
	void ApplyDisplay() const;
	bool CommitVideo() const;
	void ApplyBlur() const;
	void DefaultVideo();
};

UCLASS()
class ADVENTURETOOLKIT_API UAdventurePreferences : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() FAdventureSettings Settings;
};
