#include "AdventureGameMode.h"
#include "AdventureMenuWidget.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"

namespace
{
	const TCHAR* const Modes[] = {TEXT("独占全屏"),TEXT("无边框全屏"),TEXT("窗口")};
	const TCHAR* AspectLabel(EAdventureAspectRatio Aspect)
	{
		return Aspect == EAdventureAspectRatio::TwoToOne ? TEXT("2:1") : TEXT("2.39:1");
	}

	const TCHAR* RenderPathLabel(bool bHigh)
	{
		return bHigh ? TEXT("高画质    ·    DX12 光追") : TEXT("低画质    ·    DX11");
	}

	int32 Cycle(int32 Value, int32 Direction, int32 Count)
	{
		return (Value+Count+Direction)%Count;
	}

	FString Percent(int32 Value) { return FString::Printf(TEXT("%d%%"),Value); }
	FString Toggle(bool bEnabled) { return bEnabled ? TEXT("开") : TEXT("关"); }
}

bool AAdventurePlayerController::IsSettingUp() const
{
	return Screen == EAdventureScreen::SetupDisplay || Screen == EAdventureScreen::SetupAspect || Screen == EAdventureScreen::SetupQuality;
}

void AAdventurePlayerController::DrawSetup()
{
	auto* Box = Menu->Options.Get();
	if (Screen == EAdventureScreen::SetupDisplay)
	{
		Menu->Kicker->SetText(FText::FromString(TEXT("初次设置    1 / 3")));
		Menu->Title->SetText(FText::FromString(TEXT("显示模式")));
		for (auto Mode : {EWindowMode::WindowedFullscreen, EWindowMode::Windowed, EWindowMode::Fullscreen})
		{
			Add(Box,Modes[Mode],[this,Mode]()
			{
				Draft = Library->Settings;
				Draft.Mode = Mode;
				const FIntPoint Desktop = UGameUserSettings::GetGameUserSettings()->GetDesktopResolution();
				if (Desktop.X > 0 && Desktop.Y > 0)
					Draft.Resolution = Mode == EWindowMode::Windowed ? FAdventureSettings::InitialWindowSize(Desktop) : Desktop;
				Open(EAdventureScreen::SetupAspect);
			});
		}
		return;
	}

	if (Screen == EAdventureScreen::SetupAspect)
	{
		Menu->Kicker->SetText(FText::FromString(TEXT("初次设置    2 / 3    ·    窗口大小不变")));
		Menu->Title->SetText(FText::FromString(TEXT("画面宽高比")));
		for (auto Aspect : {EAdventureAspectRatio::Scope, EAdventureAspectRatio::TwoToOne})
		{
			Add(Box,AspectLabel(Aspect),[this,Aspect]()
			{
				Draft.SceneAspect = Aspect;
				Open(EAdventureScreen::SetupQuality);
			});
		}
		Add(Box,TEXT("上一步"),[this](){ Back(); });
		return;
	}

	Menu->Kicker->SetText(FText::FromString(FString::Printf(TEXT("3 / 3    ·    %s    ·    %s"),Modes[Draft.Mode],AspectLabel(Draft.SceneAspect))));
	Menu->Title->SetText(FText::FromString(TEXT("画面质量")));
	for (bool bHigh : {true,false})
	{
		if (bHigh && Library->IsLumenUnavailable())
		{
			Add(Box,TEXT("高画质    ·    光追不可用"),nullptr);
			continue;
		}
		Add(Box,RenderPathLabel(bHigh),[this,bHigh]()
		{
			Draft.SetRenderPath(bHigh);
			ApplyDraft();
		});
	}
	Add(Box,TEXT("上一步"),[this](){ Back(); });
}

void AAdventurePlayerController::Setting(const FString& Label,const FString& Value,TFunction<void(int32)> Change)
{
	if (!Change)
	{
		auto* Fixed = Add(Menu->Rows,Label,nullptr,Value);
		if (Fixed->bUseTemplateLayout) Fixed->Secondary->SetVisibility(ESlateVisibility::Hidden);
		return;
	}
	auto* Row = Add(Menu->Rows,Label,[](){},Value + TEXT("    ＋"));
	Row->Action = [this,Change=MoveTemp(Change)](int32 Direction)
	{
		Change(Direction == 0 ? 1 : Direction);
		Draw(true);
	};
	Secondary(Row,TEXT("－"),[Row](){ Row->Action(-1); });
}

void AAdventurePlayerController::DrawSettings()
{
	Menu->Heading->SetText(FText::FromString(TEXT("系统设置")));
	const TCHAR* Titles[] = {TEXT("游戏"),TEXT("画面"),TEXT("声音"),TEXT("按键")};
	for (int32 I=0; I<4; ++I)
	{
		auto* Item = Add(Menu->Tabs, Titles[I],[this,I]()
		{
			Library->StopPreview();
			Tab = I;
			Listening = INDEX_NONE;
			Draw();
		});
		Item->SetActive(Tab == I);
	}
	Menu->Notes->SetText(FText::FromString(FString::Printf(TEXT("点击一行向前切换，点 － 向后切换。也可用 %s / %s 调整，应用后保存。"),
		*KeyName(EAdventureKey::Left),*KeyName(EAdventureKey::Right))));
	switch (Tab)
	{
	case 0:
		Setting(TEXT("文字速度"),Draft.Speed ? FString::Printf(TEXT("每秒 %d 字"),Draft.Speed) : TEXT("瞬间显示"),
			[this](int32 D){ Draft.Speed = 5 * Cycle(Draft.Speed/5,D,21); });
		Setting(TEXT("自动阅读间隔"),FString::Printf(TEXT("%.1f 秒"),Draft.AutoDelay),
			[this](int32 D){ Draft.AutoDelay = .5f * (1+Cycle(FMath::RoundToInt(Draft.AutoDelay*2)-1,D,20)); });
		Setting(TEXT("快进范围"),Draft.bReadOnly ? TEXT("仅已读") : TEXT("全部"),
			[this](int32){ Draft.bReadOnly = !Draft.bReadOnly; });
		Setting(TEXT("字体大小"),Percent(Draft.Font),[this](int32 D){ Draft.Font = 80+5*Cycle((Draft.Font-80)/5,D,15); });
		Setting(TEXT("对话框不透明度"),Percent(Draft.Opacity),[this](int32 D){ Draft.Opacity = 5*Cycle(Draft.Opacity/5,D,21); });
		break;
	case 1: DrawVideo(); break;
	case 2: DrawAudio(); break;
	case 3:
		Menu->Notes->SetText(FText::FromString(Listening < 0 ? TEXT("点击要修改的操作，再按新键。Alt + Enter 可切换全屏。") : TEXT("请按下新按键…")));
		for (int32 I=0; I<Draft.Keys.Num(); ++I)
		{
			const FString Name = Listening == I ? TEXT("等待输入…") : Draft.Keys[I].GetDisplayName().ToString();
			Add(Menu->Rows,FAdventureSettings::KeyLabel(I),[this,I]()
			{
				Listening = I;
				Draw(true);
			},Name);
		}
		break;
	}
	Add(Menu->Footer,TEXT("恢复默认"),[this]()
	{
		Listening = INDEX_NONE;
		Draft = Library->Defaults();
		Library->Mix(Draft);
		Draw();
	});
	Add(Menu->Footer,TEXT("应用"),[this](){ ApplyDraft(); });
}

void AAdventurePlayerController::DrawVideo()
{
	static const TArray<int32> Rates = {30,60,90,120,144,240,0};
	static const TCHAR* Names[] = {TEXT("抗锯齿"),TEXT("阴影"),TEXT("纹理"),TEXT("特效"),TEXT("后处理"),
		TEXT("视距"),TEXT("植被"),TEXT("着色"),TEXT("地形"),TEXT("全局光照"),TEXT("反射")};
	static const TCHAR* Quality[] = {TEXT("低"),TEXT("中"),TEXT("高"),TEXT("极高"),TEXT("电影级"),TEXT("自定义")};
	const bool bLumen = Draft.bUseLumenRT;
	Setting(TEXT("显示模式"), Modes[Draft.Mode],[this](int32 D){ Draft.Mode = Cycle(Draft.Mode,D,3); });
	TFunction<void(int32)> Change;
	if (Draft.Mode != 1 && Resolutions.Num()>1)
	{
		Change = [this](int32 D)
		{
			Draft.Resolution = Resolutions[Cycle(Resolutions.IndexOfByKey(Draft.Resolution),D,Resolutions.Num())];
		};
	}
	Setting(TEXT("分辨率"),Draft.Mode == 1 ? TEXT("跟随桌面") : FString::Printf(TEXT("%d × %d"),Draft.Resolution.X,Draft.Resolution.Y),MoveTemp(Change));
	Setting(TEXT("画面宽高比"),AspectLabel(Draft.SceneAspect),[this](int32)
	{
		Draft.SceneAspect = Draft.SceneAspect == EAdventureAspectRatio::Scope ? EAdventureAspectRatio::TwoToOne : EAdventureAspectRatio::Scope;
	});
	Setting(TEXT("帧率限制"),Draft.Limit ? FString::FromInt(Draft.Limit) : TEXT("无限制"),
		[this](int32 D){ Draft.Limit = Rates[Cycle(Rates.IndexOfByKey(Draft.Limit),D,Rates.Num())]; });
	Setting(TEXT("垂直同步"),Toggle(Draft.bVSync),[this](int32){ Draft.bVSync = !Draft.bVSync; });
	if (Story) Setting(TEXT("渲染模式"),TEXT("请在标题页切换"),nullptr);
	else if (Library->IsLumenUnavailable()) Setting(TEXT("渲染模式"),TEXT("DX11 · 光追不可用"),nullptr);
	else Setting(TEXT("渲染模式（需重启）"),RenderPathLabel(bLumen),[this](int32){ Draft.SetRenderPath(!Draft.bUseLumenRT); });
	const int32 Count = bLumen ? 11 : 9;
	int32 Preset = Draft.Quality[0];
	for (int32 I=1; I<Count; ++I) if (Draft.Quality[I] != Preset) Preset = 5;
	Setting(TEXT("画质预设"),Quality[Preset],[this,Preset,Count](int32 D)
	{
		for (int32 I=0; I<Count; ++I) Draft.Quality[I] = Cycle(Preset == 5 && D>0 ? -1 : Preset,D,5);
	});
	Setting(TEXT("渲染比例"),Percent(Draft.Scale),[this](int32 D){ Draft.Scale = 50+5*Cycle((Draft.Scale-50)/5,D,11); });
	for (int32 I=0; I<Draft.Quality.Num(); ++I)
	{
		if (I>=Count) Setting(Names[I],TEXT("当前渲染路径不可用"),nullptr);
		else Setting(Names[I],Quality[Draft.Quality[I]],[this,I](int32 D){ Draft.Quality[I] = Cycle(Draft.Quality[I],D,5); });
	}
	Setting(TEXT("动态模糊"),Toggle(Draft.bBlur),[this](int32){ Draft.bBlur = !Draft.bBlur; });
}

void AAdventurePlayerController::DrawAudio()
{
	static const TCHAR* Names[] = {TEXT("主音量"),TEXT("背景音乐"),TEXT("角色语音"),TEXT("游戏音效"),TEXT("环境声音"),TEXT("界面音效")};
	Menu->Notes->SetText(FText::FromString(FString::Printf(TEXT("拖动滑块调节音量，点击通道试听。%s 切换静音。"), *KeyName(EAdventureKey::Space))));
	for (int32 I=0; I<Draft.Volumes.Num(); ++I)
	{
		auto* Row = Add(Menu->Rows,Names[I],[](){},Percent(Draft.Volumes[I]));
		Row->Volume->SetValue(Draft.Volumes[I]*.01f);
		Row->Volume->SetVisibility(ESlateVisibility::Visible);
		Row->Volume->OnValueChanged.AddDynamic(Row,&UAdventureControlWidget::Changed);
		Row->Adjust = [this,I,Row](float V)
		{
			Draft.Volumes[I] = FMath::RoundToInt(V*100);
			Row->Detail->SetText(FText::FromString(Percent(Draft.Volumes[I])));
			Library->Mix(Draft,I);
		};
		Row->Action = [this,I,Row](int32 D)
		{
			if (D != 0)
			{
				const float Value = FMath::Clamp(Draft.Volumes[I]+D*5,0,100)*.01f;
				Row->Volume->SetValue(Value);
				Row->Adjust(Value);
			}
			else Library->Mix(Draft,I);
		};
		Secondary(Row,Draft.Muted[I] ? TEXT("取消静音") : TEXT("静音"),[this,I]()
		{
			Draft.Muted[I] = !Draft.Muted[I];
			Library->Mix(Draft,I);
			Draw(true);
		});
	}
}

void AAdventurePlayerController::ApplyDraft()
{
	Listening = INDEX_NONE;
	if (!Library->ApplySettings(Draft))
	{
		Toast(TEXT("设置无效，请检查按键或恢复默认"));
		return;
	}
	if (Library->SecondsLeft()) Open(EAdventureScreen::Video);
	else FinishSettings();
}

void AAdventurePlayerController::FinishSettings()
{
	if (Library->IsRestartPending() && !GIsEditor && !Story)
	{
		Open(EAdventureScreen::Restart);
		return;
	}
	ReturnFromPreview();
	if (Library->IsRestartPending()) Toast(TEXT("已保存，下次独立启动游戏时生效"));
	else if (Library->Notice.IsEmpty()) Toast(TEXT("设置已应用"));
}

void AAdventurePlayerController::RestartGame()
{
	if (GIsEditor || Story || Library->IsSaving()) return;
	const FString Args = FAdventureSettings::RestartArguments(FCommandLine::GetOriginal());
	FProcHandle Child = FPlatformProcess::CreateProc(FPlatformProcess::ExecutablePath(),*Args,true,false,false,nullptr,0,nullptr,nullptr);
	if (!Child.IsValid())
	{
		Toast(TEXT("启动失败，请手动重启游戏"));
		return;
	}
	FPlatformProcess::CloseProc(Child);
	FPlatformMisc::RequestExit(false,TEXT("Adventure: change graphics API"));
}
