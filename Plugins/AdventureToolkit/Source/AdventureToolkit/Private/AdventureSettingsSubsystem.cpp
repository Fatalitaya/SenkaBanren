#include "AdventureSettingsSubsystem.h"
#include "AdventureGameInstance.h"
#include "AdventureSaveSubsystem.h"
#include "AdventureSaveCodec.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundBase.h"

bool UAdventureSettingsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Outer->IsA<UAdventureGameInstance>() && Super::ShouldCreateSubsystem(Outer);
}

void UAdventureSettingsSubsystem::Load(UAdventureSaveSubsystem* InLibrary)
{
	Library = InLibrary;
	Game = Library->Game;
	const auto* User = UGameplayStatics::DoesSaveGameExist(Game->PreferencesSlot,0) ? AdventureSave::Decode<UAdventurePreferences>(Game->PreferencesSlot) : nullptr;
	bHasPreferences = User && User->Settings.IsValid();
	if (bHasPreferences) Library->Settings = User->Settings;
	Library->Settings.ReadVideo();
	// Compare only the preference that started this process. A later switch may be deferred.
	const TCHAR* Args = FCommandLine::Get();
	bLumenUnavailable = !GIsEditor && Library->Settings.bUseLumenRT && !FAdventureSettings::SupportsLumen() &&
		!FParse::Param(Args,TEXT("dx11")) && !FParse::Param(Args,TEXT("d3d11")) && !FParse::Param(Args,TEXT("nullrhi"));
	Library->Settings.ApplyBlur();
}

bool UAdventureSettingsSubsystem::ApplyRendererFallback()
{
	// Wait until BeginPlay. During Initialize the engine still skips scalability changes.
	if (!bLumenUnavailable || !Library->Settings.bUseLumenRT) return false;
	Library->Settings.SetRenderPath(false);
	const bool bSaved = Library->Settings.CommitVideo();
	bRestartPending = bSaved && Library->Settings.NeedsRestart();
	Library->Notice = bSaved ? TEXT("硬件光追不可用，已改用低画质") : TEXT("硬件光追不可用，低画质设置保存失败");
	return bRestartPending;
}

void UAdventureSettingsSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(DisplayTimer);
	if (Deadline > 0) Library->Settings.ApplyDisplay();
	if (bMixActive) UGameplayStatics::PopSoundMixModifier(this, Game->VolumeMix);
	Super::Deinitialize();
}

void UAdventureSettingsSubsystem::Mix(const FAdventureSettings& Values, int32 Preview)
{
	auto* Levels = Game->VolumeMix.Get();
	if (!Levels || !GetWorld()) return;
	if (!bMixActive)
	{
		UGameplayStatics::PushSoundMixModifier(this,Levels);
		bMixActive = true;
	}
	for (int32 I=0; I<Values.Volumes.Num(); ++I)
	{
		auto* Channel = Game->SoundClasses.FindRef(EAdventureAudioBus(I)).Get();
		if (!Channel) continue;
		const float Gain = Values.Muted[I] ? 0 : Values.Volumes[I]*.01f;
		UGameplayStatics::SetSoundMixClassOverride(this,Levels,Channel,Gain,1,.04f,I==0);
	}
	if (!Game->PreviewSound || !Values.Volumes.IsValidIndex(Preview)) return;
	auto* Bus = Game->SoundClasses.FindRef(EAdventureAudioBus(Preview)).Get();
	if (!Bus) return;
	if (IsValid(Sample) && Sample->IsPlaying() && Sample->SoundClassOverride == Bus) return;
	StopPreview();
	Sample = UGameplayStatics::CreateSound2D(this,Game->PreviewSound);
	if (Sample)
	{
		Sample->SoundClassOverride = Bus;
		Sample->Play();
	}
}

void UAdventureSettingsSubsystem::StopPreview()
{
	if (IsValid(Sample)) Sample->Stop();
	Sample = nullptr;
}

FAdventureSettings UAdventureSettingsSubsystem::Defaults() const
{
	FAdventureSettings Result;
	Result.DefaultVideo();
	return Result;
}

bool UAdventureSettingsSubsystem::ApplySettings(const FAdventureSettings& Values)
{
	if (Deadline || !Values.IsValid()) return false;
	StopPreview();
	if (Values.Mode == Library->Settings.Mode && Values.Resolution == Library->Settings.Resolution)
	{
		Commit(Values);
		return true;
	}
	Proposed = Values;
	Proposed.ApplyDisplay();
	Deadline = FPlatformTime::Seconds()+15;
	DisplayTimer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,[this](float)
	{
		if (SecondsLeft() > 0) return true;
		ConfirmDisplay(false);
		return false;
	}));
	return true;
}

int32 UAdventureSettingsSubsystem::SecondsLeft() const
{
	return Deadline > 0 ? FMath::Max(0,FMath::CeilToInt(Deadline-FPlatformTime::Seconds())) : 0;
}

void UAdventureSettingsSubsystem::ConfirmDisplay(bool bKeep)
{
	if (!Deadline) return;
	Deadline = 0;
	FTSTicker::GetCoreTicker().RemoveTicker(DisplayTimer);
	if (bKeep) Commit(Proposed);
	else
	{
		Library->Settings.ApplyDisplay();
		Mix(Library->Settings);
		Library->Notice = TEXT("已恢复原显示设置");
	}
}

void UAdventureSettingsSubsystem::Commit(const FAdventureSettings& Values)
{
	const bool bChangeRenderer = !bHasPreferences || Library->Settings.bUseLumenRT != Values.bUseLumenRT;
	Library->Settings = Values;
	const bool bSavedVideo = Library->Settings.CommitVideo();
	Library->OnSettingsApplied.Broadcast();
	Mix(Library->Settings);
	Library->ApplyReading();
	auto* Prefs = NewObject<UAdventurePreferences>(this);
	Prefs->Settings = Library->Settings;
	// Allow play even if the profile cannot be written. Setup will retry on the next launch.
	bHasPreferences = true;
	const bool bSaved = AdventureSave::SaveProfile(Prefs,Game->PreferencesSlot) && bSavedVideo;
	bRestartPending = bSaved && bChangeRenderer && Library->Settings.NeedsRestart();
	if (!bSaved) Library->Notice = TEXT("设置保存失败");
}
