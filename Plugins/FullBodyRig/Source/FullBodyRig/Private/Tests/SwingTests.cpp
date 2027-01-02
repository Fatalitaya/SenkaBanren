#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNode_FullBodySwing.h"
#include "Animation/AnimInstanceProxy.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodySwingTest, "Plugins.FullBodyRig.Swing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFullBodySwingTest::RunTest(const FString& Parameters)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Test mesh"), Mesh))
	{
		return false;
	}

	FMemMark Mark(FMemStack::Get());
	FAnimInstanceProxy Proxy;
	const TArray<FBoneIndexType> Indices{ 0 };
	Proxy.GetRequiredBones().InitializeTo(Indices, UE::Anim::FCurveFilterSettings(), *Mesh);
	FComponentSpacePoseContext Pose(&Proxy);
	Pose.Pose.InitPose(&Proxy.GetRequiredBones());
	FAnimNode_FullBodySwing Node;
	Node.GravityScale = 0.f;
	Node.MaxAngle = 8.f;
	FFullBodySwingBone& Bone = Node.Bones.AddDefaulted_GetRef();
	Bone.Bone.BoneName = Mesh->GetRefSkeleton().GetBoneName(0);
	Bone.LocalTip = FVector(0, 0, -10);
	Node.InitializeBoneReferences(Proxy.GetRequiredBones());

	auto Step = [&](double X, float Dt = 1.f / 60.f)
	{
		Pose.Pose.SetComponentSpaceTransform(FCompactPoseBoneIndex(0), FTransform(FVector(X, 0, 0)));
		Node.UpdateInternal(FAnimationUpdateContext(&Proxy, Dt));
		TArray<FBoneTransform> Out;
		Node.EvaluateSkeletalControl_AnyThread(Pose, Out);
		TestEqual(TEXT("Only the configured pivot is written"), Out.Num(), 1);
		return Out.IsEmpty() ? FTransform::Identity : Out[0].Transform;
	};

	Step(0);
	const FTransform Moving = Step(10);
	TestEqual(TEXT("Pivot follows the input"), Moving.GetLocation(), FVector(10, 0, 0));
	TestTrue(TEXT("Tip lags behind"), Moving.TransformPosition(Bone.LocalTip).X < 9.9);
	TestTrue(TEXT("Angle is limited"), Moving.GetRotation().GetAngle() <= FMath::DegreesToRadians(8.001));
	TestTrue(TEXT("Paused evaluation holds the pose"), Step(10, 0.f).Equals(Moving));
	for (int32 I = 0; I < 60; ++I)
	{
		Step(10);
	}
	TestTrue(TEXT("Damping returns to the animation"), Step(10).GetRotation().IsIdentity());
	TestTrue(TEXT("Teleport resets inertia"), Step(110).GetRotation().IsIdentity());
	Step(112);
	Node.ResetDynamics(ETeleportType::ResetPhysics);
	TestTrue(TEXT("Explicit reset"), Step(112).GetRotation().IsIdentity());

	FFullBodyFloorInfluence& Contact = Node.FloorSamples.AddDefaulted_GetRef().Influences.AddDefaulted_GetRef();
	Contact.Bone = Bone.Bone;
	Contact.LocalPoint = FVector(10, 0, -1);
	Node.FloorClearance = 0.f;
	Node.InitializeBoneReferences(Proxy.GetRequiredBones());
	const FTransform Resting = Step(0);
	TestTrue(TEXT("Contact lifts the edge"), Resting.TransformPosition(Contact.LocalPoint).Z >= -0.01);
	TestTrue(TEXT("Contact preserves the pivot"), Resting.GetLocation().IsZero());
	return true;
}

#endif
