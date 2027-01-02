#include "Modules/ModuleManager.h"

#include "Framework/Docking/TabManager.h"
#include "SFullBodyPosePanel.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "FullBodyRigEditor"

class FFullBodyRigEditorModule final : public IModuleInterface
{
	inline static const FName TabName = TEXT("FullBodyPose");

	void RegisterMenus()
	{
		FToolMenuOwnerScoped Owner(this);
		auto* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
		Menu->FindOrAddSection(TEXT("Animation"), LOCTEXT("Animation", "动画")).AddMenuEntry(
			TabName, LOCTEXT("PoseTab", "全身摆姿"), LOCTEXT("PoseTip", "打开角色控制器、姿势库和序列工具"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh"),
			FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(TabName); })));
	}

public:
	virtual void StartupModule() override
	{
		if (IsRunningCommandlet()) return;
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SFullBodyPosePanel)];
		}))
		.SetDisplayName(LOCTEXT("PoseTab", "全身摆姿"))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "ClassIcon.SkeletalMesh"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCinematicsCategory());
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FFullBodyRigEditorModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		if (IsRunningCommandlet()) return;
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			if (auto Tab = FGlobalTabmanager::Get()->FindExistingLiveTab(TabName)) Tab->RequestCloseTab();
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
		}
	}
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FFullBodyRigEditorModule, FullBodyRigEditor)
