#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "PoseLabGameMode.generated.h"

/** Only the pose lab opts into these controls. Keep the project's normal story controller intact. */
UCLASS()
class FULLBODYRIG_API APoseLabGameMode final : public AGameModeBase
{
	GENERATED_BODY()
public:
	APoseLabGameMode();
};

UCLASS()
class FULLBODYRIG_API APoseLabPlayerController final : public APlayerController
{
	GENERATED_BODY()
public:
	virtual void SetViewTarget(AActor* Target, FViewTargetTransitionParams Params = FViewTargetTransitionParams()) override;
	virtual void SetupInputComponent() override;
private:
	void View(FKey Key);
	void TogglePlayback();
};
