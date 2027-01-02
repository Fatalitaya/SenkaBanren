#include "Modules/ModuleManager.h"

#if !UE_BUILD_SHIPPING
namespace FullBodyRig
{
	void StartPlaybackCheck();
	void StopPlaybackCheck();
}
#endif

class FFullBodyRigModule final : public IModuleInterface
{
#if !UE_BUILD_SHIPPING
	virtual void StartupModule() override { FullBodyRig::StartPlaybackCheck(); }
	virtual void ShutdownModule() override { FullBodyRig::StopPlaybackCheck(); }
#endif
};

IMPLEMENT_MODULE(FFullBodyRigModule, FullBodyRig)
