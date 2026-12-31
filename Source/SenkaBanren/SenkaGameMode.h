#pragma once

#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "SenkaGameMode.generated.h"

UCLASS()
class SENKABANREN_API ASenkaPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASenkaPlayerController();
};

UCLASS()
class SENKABANREN_API ASenkaGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASenkaGameMode();
};
