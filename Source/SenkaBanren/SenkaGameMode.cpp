#include "SenkaGameMode.h"

ASenkaPlayerController::ASenkaPlayerController()
{
	// NoCapture controls viewport capture. The focused viewport also needs a visible cursor.
	bShowMouseCursor = true;
}

ASenkaGameMode::ASenkaGameMode()
{
	PlayerControllerClass = ASenkaPlayerController::StaticClass();
}
