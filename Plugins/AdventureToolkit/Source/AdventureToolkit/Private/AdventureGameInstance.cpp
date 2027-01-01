#include "AdventureGameInstance.h"

#include "AdventureChapter.h"
#include "AdventureSaveSubsystem.h"
#include "AdventureStorySubsystem.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "MoviePlayer.h"
#include "SAdventureLoadingScreen.h"

void UAdventureGameInstance::Init()
{
	Super::Init();
	if (!IsRunningCommandlet() && !IsDedicatedServerInstance())
	{
		FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &ThisClass::BeforeMapLoad);
		FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::AfterMapLoad);
	}
}

void UAdventureGameInstance::Shutdown()
{
	FCoreUObjectDelegates::PreLoadMapWithContext.RemoveAll(this);
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	FinishMapLoad();
	EndLoading();
	Super::Shutdown();
}

void UAdventureGameInstance::BeforeMapLoad(const FWorldContext& Context, const FString&)
{
	if (&Context != GetWorldContext()) return;
	if (auto* Library = GetSubsystem<UAdventureSaveSubsystem>()) Library->Flush();
	// A second travel can start before the first destination has drawn.
	if (auto* View = PendingViewport.Get()) View->OnEndDraw().RemoveAll(this);
	PendingViewport.Reset();
	if (bAutoLoadingScreen) SetLoading(bMapLoading, true);
	else if (bManualLoading) ShowLoadingScreen();
}

void UAdventureGameInstance::AfterMapLoad(UWorld* World)
{
	// UE pairs a failed LoadMap with a null world. Ignore other PIE instances.
	if (!bMapLoading || PendingViewport.IsValid() || (World && World->GetGameInstance() != this)) return;
	auto* View = GetGameViewportClient();
	if (World && View && View->Viewport && FApp::CanEverRender())
	{
		PendingViewport = View;
		View->OnEndDraw().AddUObject(this, &ThisClass::FinishMapLoad);
		// Return the window to the engine before it draws the destination.
		StopLoadingMovie();
	}
	else FinishMapLoad();
}

void UAdventureGameInstance::FinishMapLoad()
{
	if (auto* View = PendingViewport.Get()) View->OnEndDraw().RemoveAll(this);
	PendingViewport.Reset();
	SetLoading(bMapLoading, false);
}

void UAdventureGameInstance::BeginLoading()
{
	SetLoading(bManualLoading, true);
}

void UAdventureGameInstance::EndLoading()
{
	SetLoading(bManualLoading, false);
}

void UAdventureGameInstance::SetLoading(bool& Request, bool bActive)
{
	const bool bWasLoading = IsLoading();
	Request = bActive;
	if (bActive)
	{
		// A held screen may have returned to normal viewport rendering since the last load.
		ShowLoadingScreen();
		if (!bWasLoading) OnLoadingStarted.Broadcast();
	}
	else if (bWasLoading && !IsLoading())
	{
		StopLoadingMovie();
		if (auto* View = GetGameViewportClient(); View && LoadingScreen)
			View->RemoveViewportWidgetContent(LoadingScreen.ToSharedRef());
		LoadingScreen.Reset();
		OnLoadingFinished.Broadcast();
	}
}

void UAdventureGameInstance::ShowLoadingScreen()
{
	auto* View = GetGameViewportClient();
	if (!View || !FApp::CanEverRender() || !FSlateApplication::IsInitialized() || MovieFinishedHandle.IsValid()) return;

	if (LoadingScreen) View->RemoveViewportWidgetContent(LoadingScreen.ToSharedRef());
	else
	{
		const auto* Journey = GetSubsystem<UAdventureStorySubsystem>();
		const auto* Book = Journey ? Journey->LoadingChapter() : Chapter.Get();
		LoadingScreen = SNew(SAdventureLoadingScreen, Book ? Book->Title : FText::GetEmpty(), LoadingText);
	}

	auto* Player = IsMoviePlayerEnabled() ? GetMoviePlayer() : nullptr;
	if (Player && Player->IsInitialized() && !Player->IsMovieCurrentlyPlaying() && !Player->LoadingScreenIsPrepared())
	{
		// Never wait for a future Blueprint tick while the engine is joining the loading thread.
		FLoadingScreenAttributes Screen;
		Screen.WidgetLoadingScreen = LoadingScreen;
		Screen.bMoviesAreSkippable = false;
		Player->SetupLoadingScreen(Screen);
		if (Player->PlayMovie())
		{
			MovieFinishedHandle = Player->OnMoviePlaybackFinished().AddUObject(this, &ThisClass::OnLoadingMovieFinished);
			// A manual request can start after the engine's usual WaitForMovieToFinish this frame.
			FCoreDelegates::OnEndFrame.AddUObject(this, &ThisClass::StopLoadingMovie);
			return;
		}
		Player->SetupLoadingScreen(FLoadingScreenAttributes());
	}

	// PIE and single-threaded rendering have no threaded movie player.
	View->AddViewportWidgetContent(LoadingScreen.ToSharedRef(), MAX_int32);
}

void UAdventureGameInstance::StopLoadingMovie()
{
	if (!MovieFinishedHandle.IsValid()) return;
	if (auto* Player = GetMoviePlayer(); Player && Player->IsMovieCurrentlyPlaying())
	{
		Player->StopMovie();
		Player->WaitForMovieToFinish();
	}
	else OnLoadingMovieFinished();
}

void UAdventureGameInstance::OnLoadingMovieFinished()
{
	FCoreDelegates::OnEndFrame.RemoveAll(this);
	if (auto* Player = GetMoviePlayer()) Player->OnMoviePlaybackFinished().Remove(MovieFinishedHandle);
	MovieFinishedHandle.Reset();

	// MoviePlayer has detached the widget. Reuse it for any remaining frames of a manual hold.
	if (auto* View = GetGameViewportClient(); View && IsLoading() && LoadingScreen)
		View->AddViewportWidgetContent(LoadingScreen.ToSharedRef(), MAX_int32);
}
