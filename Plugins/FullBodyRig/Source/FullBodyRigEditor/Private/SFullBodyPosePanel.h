#pragma once

#include "CoreMinimal.h"
#include "FullBodyPoseAsset.h"
#include "FullBodyPoseSession.h"
#include "Widgets/SCompoundWidget.h"

class SFullBodyPosePanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFullBodyPosePanel) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&);
	virtual void Tick(const FGeometry&, double, float) override;
#if WITH_DEV_AUTOMATION_TESTS
	FFullBodyPoseSession& TestSession() { return Session; }
#endif
private:
	using Part = EFullBodyPart;
	using Widget = TSharedRef<SWidget>;
	FFullBodyPoseSession Session;
	TStrongObjectPtr<UFullBodyPoseAsset> LibraryPose;
	bool bLayered = true;
	bool bMirror = false;
	float Alpha = 1.f;

	Widget GroupButton(Part Region, const TCHAR* Title, FName Joint = NAME_None);
	Widget Limbs(Part Region);
	Widget Grip(bool bLeft, FName Finger);
	Widget Hands();
	Widget Layers();
	Widget Library();
	void SavePose();
	void ApplyPose();
};
