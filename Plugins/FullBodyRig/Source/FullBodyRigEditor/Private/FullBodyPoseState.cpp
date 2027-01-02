#include "FullBodyPoseSession.h"

#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Misc/ITransaction.h"

void UFullBodyPoseState::OnManualInput(FName Control, const FRigControlValue& Value)
{
	// Join the edit mode's existing transaction, including multi-handle drags.
	// The new value may not reach the hierarchy until the next forward solve.
	if (!GUndo || GIsTransacting || !Rig.IsValid() || !Rig->Ready()) return;
	const FGuid Id = GUndo->GetContext().TransactionId;
	if (Id != LastDrag)
	{
		Capture();
		Modify(false);
		LastDrag = Id;
	}
	if (Values.Contains(Control)) Values[Control] = Value;
}

void UFullBodyPoseState::Capture()
{
	Values.Reset();
	if (!Rig.IsValid() || !Rig->Ready()) return;
	for (FName Name : Rig->Controls(EFullBodyPart::All))
	{
		if (Rig->FindControl(Name)) Values.Add(Name, Rig->ChannelValue(Name));
	}
}

void UFullBodyPoseState::PostEditUndo()
{
	Super::PostEditUndo();
	if (!Rig.IsValid() || !Rig->Ready() || !Mesh.IsValid()) return;
	for (const auto& Value : Values)
	{
		if (Rig->FindControl(Value.Key))
			Rig->SetControlValueImpl(Value.Key, Value.Value, false, {}, false, false, true);
	}
	Rig->Evaluate_AnyThread();
	Mesh->RefreshBoneTransforms();
	if (GEditor) GEditor->RedrawLevelEditingViewports();
}
