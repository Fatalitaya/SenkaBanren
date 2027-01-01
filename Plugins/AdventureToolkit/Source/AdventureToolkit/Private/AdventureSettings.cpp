#include "AdventureSettings.h"
#include "GameFramework/GameUserSettings.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "RenderUtils.h"
#include "Misc/ConfigCacheIni.h"
#include "HAL/IConsoleManager.h"

FAdventureSettings::FAdventureSettings()
{
	Volumes = {100, 70, 100, 80, 80, 80};
	Muted.Init(false, Volumes.Num());
	Keys = {
		EKeys::LeftMouseButton, EKeys::SpaceBar, EKeys::Enter, EKeys::RightMouseButton, EKeys::Escape,
		EKeys::MouseScrollUp, EKeys::PageUp, EKeys::A, EKeys::LeftControl, EKeys::RightControl, EKeys::Tab,
		EKeys::H, EKeys::MiddleMouseButton, EKeys::F5, EKeys::F9, EKeys::S, EKeys::L, EKeys::M,
		EKeys::Up, EKeys::Down, EKeys::Left, EKeys::Right, EKeys::F11,
		EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine
	};
	SetRenderPath(false);
}

FString FAdventureSettings::KeyLabel(int32 Index)
{
	static const TCHAR* Names[] = {
		TEXT("推进"), TEXT("推进 · 备用"), TEXT("确认 / 推进"), TEXT("菜单 / 返回"), TEXT("菜单 / 返回 · 备用"),
		TEXT("历史记录"), TEXT("历史记录 · 备用"), TEXT("自动阅读"), TEXT("按住快进"), TEXT("按住快进 · 备用"), TEXT("切换快进"),
		TEXT("隐藏界面"), TEXT("隐藏界面 · 备用"), TEXT("快速保存"), TEXT("快速读取"), TEXT("保存"), TEXT("读取"), TEXT("剧情路线"),
		TEXT("向上"), TEXT("向下"), TEXT("向左"), TEXT("向右"), TEXT("切换全屏")
	};
	return Index < UE_ARRAY_COUNT(Names) ? FString(Names[Index]) : FString::Printf(TEXT("选择分支 %d"), Index - int32(EAdventureKey::One) + 1);
}

bool FAdventureSettings::Rebind(int32 Index, FKey Key)
{
	if (!Keys.IsValidIndex(Index) || !Key.IsValid() || Key.IsAnalog() || Key.IsGamepadKey() ||
		Key == EKeys::Tilde || Key == EKeys::LeftAlt || Key == EKeys::RightAlt ||
		(Keys.Contains(Key) && Keys[Index] != Key)) return false;
	Keys[Index] = Key;
	return true;
}

bool FAdventureSettings::IsValid() const
{
	if (SceneAspect != EAdventureAspectRatio::Scope && SceneAspect != EAdventureAspectRatio::TwoToOne) return false;
	if (!FMath::IsWithinInclusive(Font,80,150) || !FMath::IsWithinInclusive(Opacity,0,100)) return false;
	if (Keys.Num() != int32(EAdventureKey::Count) || Volumes.Num() != 6 || Muted.Num() != 6 || Quality.Num() != 11 ||
		!FMath::IsWithinInclusive(Mode,0,2) || !FMath::IsWithinInclusive(Speed,0,100) ||
		!FMath::IsWithinInclusive(AutoDelay,0.f,10.f) || !FMath::IsWithinInclusive(Scale,50,100)) return false;
	TSet<FKey> Used;
	for (const FKey& Key : Keys)
	{
		if (!Key.IsValid() || Used.Contains(Key)) return false;
		Used.Add(Key);
	}
	for (int32 V : Volumes) if (V < 0 || V > 100) return false;
	for (int32 Q : Quality) if (Q < 0 || Q > 4) return false;
	return true;
}

bool FAdventureSettings::SupportsLumen()
{
	const auto* GI = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
	const auto* Reflections = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ReflectionMethod"));
	const auto* Hardware = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.HardwareRayTracing"));
	return RHIGetInterfaceType() == ERHIInterfaceType::D3D12 && IsRayTracingEnabled() &&
		Hardware && Hardware->GetInt() && GI && GI->GetInt() == 1 && Reflections && Reflections->GetInt() == 1;
}

FIntPoint FAdventureSettings::InitialWindowSize(FIntPoint Desktop)
{
	// Preserve the desktop proportions. Only the scene projection uses the chosen aspect.
	return FIntPoint(FMath::RoundToInt(Desktop.X * .9f), FMath::RoundToInt(Desktop.Y * .9f));
}

void FAdventureSettings::SetRenderPath(bool bHigh)
{
	// Match Windows_LumenRT and Windows, including groups saved by the previous renderer.
	bUseLumenRT = bHigh;
	Scale = bHigh ? 100 : 80;
	if (bHigh) Quality.Init(3,11);
	else Quality = {1,1,1,1,1,1,0,1,0,0,0};
}

bool FAdventureSettings::NeedsRestart() const
{
	return bUseLumenRT ? !SupportsLumen() : RHIGetInterfaceType() != ERHIInterfaceType::D3D11;
}

FString FAdventureSettings::RestartArguments(const TCHAR* CommandLine)
{
	// Keep the original project path, user directory and quoting. Explicit launch overrides
	// must not undo the newly confirmed display settings in the child process.
	FString Result, Arg;
	while (*CommandLine)
	{
		const TCHAR* Start = CommandLine;
		FParse::Token(CommandLine,Arg,false);
		if (Arg == TEXT("-dx11") || Arg == TEXT("-d3d11") || Arg == TEXT("-dx12") || Arg == TEXT("-d3d12") ||
			Arg == TEXT("-vulkan") || Arg == TEXT("-sm5") || Arg == TEXT("-sm6") || Arg == TEXT("-noraytracing") ||
			Arg.StartsWith(TEXT("-DeviceProfile=")) || Arg.StartsWith(TEXT("-DP=")) ||
			Arg == TEXT("-windowed") || Arg == TEXT("-fullscreen") || Arg.StartsWith(TEXT("-ResX=")) ||
			Arg.StartsWith(TEXT("-ResY=")) || Arg.StartsWith(TEXT("-ExecCmds="))) continue;
		if (!Result.IsEmpty() && !FChar::IsWhitespace(Result[Result.Len()-1]) && !FChar::IsWhitespace(*Start)) Result += TEXT(" ");
		Result.AppendChars(Start, int32(CommandLine-Start));
	}
	return Result.TrimStartAndEnd();
}

void FAdventureSettings::DefaultVideo()
{
	Resolution = UGameUserSettings::GetGameUserSettings()->GetDesktopResolution();
	SetRenderPath(SupportsLumen());
}

void FAdventureSettings::ReadVideo()
{
	auto* Game = UGameUserSettings::GetGameUserSettings();
	FString PreferredRHI;
	bUseLumenRT = GConfig->GetString(TEXT("D3DRHIPreference"),TEXT("PreferredRHI"),PreferredRHI,GGameUserSettingsIni)
		? PreferredRHI == TEXT("dx12") : SupportsLumen();
	Resolution = Game->GetScreenResolution();
	if (Resolution.X <= 0) Resolution = Game->GetDesktopResolution();
	Mode = Game->GetFullscreenMode();
	Limit = FMath::RoundToInt(Game->GetFrameRateLimit());
	bVSync = Game->IsVSyncEnabled();
	const auto& Q = Game->ScalabilityQuality;
	Scale = Q.ResolutionQuality == 0 ? 100 : FMath::Clamp(FMath::RoundToInt(Q.ResolutionQuality),50,100);
	Quality = {Q.AntiAliasingQuality,Q.ShadowQuality,Q.TextureQuality,Q.EffectsQuality,Q.PostProcessQuality,
		Q.ViewDistanceQuality,Q.FoliageQuality,Q.ShadingQuality,Q.LandscapeQuality,Q.GlobalIlluminationQuality,Q.ReflectionQuality};
}

void FAdventureSettings::ApplyDisplay() const
{
	auto* Game = UGameUserSettings::GetGameUserSettings();
	Game->SetFullscreenMode(EWindowMode::Type(Mode));
	Game->SetScreenResolution(Resolution);
	Game->ApplyResolutionSettings(false);
}

void FAdventureSettings::ApplyBlur() const
{
	if (auto* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
		Var->Set(bBlur ? .5f : 0.f, ECVF_SetByGameSetting);
}

bool FAdventureSettings::CommitVideo() const
{
	auto* Game = UGameUserSettings::GetGameUserSettings();
	Game->ConfirmVideoMode();
	Game->SetFrameRateLimit(Limit);
	Game->SetVSyncEnabled(bVSync);
	Game->SetAntiAliasingQuality(Quality[0]);
	Game->SetShadowQuality(Quality[1]);
	Game->SetTextureQuality(Quality[2]);
	Game->SetVisualEffectQuality(Quality[3]);
	Game->SetPostProcessingQuality(Quality[4]);
	Game->SetViewDistanceQuality(Quality[5]);
	Game->SetFoliageQuality(Quality[6]);
	Game->SetShadingQuality(Quality[7]);
	Game->SetLandscapeQuality(Quality[8]);
	Game->SetGlobalIlluminationQuality(Quality[9]);
	Game->SetReflectionQuality(Quality[10]);
	Game->SetResolutionScaleValueEx(Scale);
	Game->ApplyNonResolutionSettings();
	ApplyBlur();
	GConfig->SetString(TEXT("D3DRHIPreference"),TEXT("PreferredRHI"),bUseLumenRT ? TEXT("dx12") : TEXT("dx11"),GGameUserSettingsIni);
	Game->SaveSettings();
	return GConfig->Flush(false,GGameUserSettingsIni);
}
