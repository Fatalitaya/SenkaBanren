#if WITH_DEV_AUTOMATION_TESTS
#include "FullBodyControlRig.h"
#include "FullBodyPoseAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

using namespace FullBodyRig;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyReachTest, "Plugins.FullBodyRig.Pose.Reach",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFullBodyReachTest::RunTest(const FString& Parameters)
{
	const FQuat Spin(FVector::ForwardVector, 0.89);
	FLimbPose P{FTransform(Spin), FTransform(Spin, FVector(30,0,0)), FTransform(Spin,FVector(55,0,0))};
	FReach Far = Solve(P, FTransform(Spin,FVector(70,0,0)), FVector(10,10,0), FVector::RightVector, 160);
	TestEqual(TEXT("Report 15 cm excess in mm"), Far.ErrorMm, 150., 1.e-6);
	TestEqual(TEXT("No stretch"), P.Length(), 55., 1.e-6);
	TestTrue(TEXT("Fully extended spin"), P.Upper.GetRotation().Equals(Spin,1.e-6));
	FReach Near = Solve(P, FTransform(Spin,FVector(38,0,0)), FVector(10,0,0), Far.Bend, 160);
	TestTrue(TEXT("Collinear warning"), Near.bPoleSingular);
	TestTrue(TEXT("Keep bend after extension"), P.Lower.GetLocation().Y > 1);
	TestTrue(TEXT("Reachable goal"), Near.ErrorMm < 1.e-4);
	Solve(P, FTransform::Identity, FVector::ZeroVector, Near.Bend, 160);
	TestTrue(TEXT("Fold limit preserves segments"), FMath::IsNearlyEqual(P.Length(), 55., 1.e-6) && !P.End.ContainsNaN());
	return true;
}

#if WITH_EDITOR
namespace FullBodyRig
{
	static UFullBodyControlRig* TestRig(FAutomationTestBase& Test, FName Character, bool bLayered)
	{
		UFullBodyRigProfile* Profile = LoadObject<UFullBodyRigProfile>(nullptr, *UFullBodyRigProfile::AssetPath(Character));
		if (!Test.TestNotNull(TEXT("Baked profile"), Profile)) return nullptr;
		auto* Mesh = NewObject<USkeletalMeshComponent>();
		Mesh->SetSkeletalMeshAsset(Profile->Mesh.LoadSynchronous());
		FString Error;
		if (!Profile->Validate(Mesh->GetSkeletalMeshAsset(), Error)) { Test.AddError(Error); return nullptr; }
		UFullBodyControlRig* Rig = UFullBodyControlRig::Create(GetTransientPackage(), Mesh, Profile, bLayered);
		if (!Test.TestNotNull(TEXT("Native Control Rig"), Rig)) return nullptr;
		Test.TestTrue(TEXT("Supports backwards solve"), Rig->SupportsEvent(FRigUnit_InverseExecution::EventName));
		Test.TestEqual(TEXT("Control count"), Rig->Controls(EFullBodyPart::All).Num(), 82);
		return Rig;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyMatchTest, "Plugins.FullBodyRig.Pose.Match",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFullBodyMatchTest::RunTest(const FString& Parameters)
{
	for (const FName Id : {FName("Sphene"), FName("Yshtola")})
	for (const bool bLayered : {false, true})
	{
		UFullBodyControlRig* Rig = TestRig(*this, Id, bLayered);
		if (!Rig) return false;
		double MaxMm = 0, MaxAngle = 0, MaxLength = 0;
		for (const auto& J : Rig->Profile->Joints)
			TestTrue(*J.Bone.ToString(), Rig->Bone(J.Id).Equals(J.RestGlobal, .001));
		for (const FFullBodyLimb& L : Rig->Profile->Limbs)
		{
			const FName Accessory = L.IsArm() ? (Left(L.Part) ? TEXT("clavicle_l") : TEXT("clavicle_r")) :
				(Left(L.Part) ? TEXT("ball_l") : TEXT("ball_r"));
			Rig->SetControlValue(FK(Accessory), FEulerTransform(FTransform(FRotator(6, 7, 2))), false);
			Rig->SetControlValue(FK(L.Upper), FEulerTransform(FTransform(FRotator(26, 19, 43))), false);
			Rig->SetControlValue(FK(L.Lower), FEulerTransform(FTransform(FRotator(-54, 13, 4))), false);
			Rig->SetControlValue(FK(L.End), FEulerTransform(FTransform(FRotator(12, -22, -15))), false);
			Rig->Evaluate_AnyThread();
			const FLimbPose Before = Rig->ReadLimb(L);
			const FTransform Keep = Rig->Bone(Accessory, true);
			TestTrue(TEXT("FK moves lower segment"), !Before.End.Equals(Rig->Profile->Joint(L.End)->RestGlobal, .01));
			for (const bool bIK : {true, false})
			{
				Rig->Match(L, bIK);
				TestEqual(TEXT("Mode"), Rig->UsesIK(L), bIK);
				const FLimbPose After = Rig->ReadLimb(L);
				MaxMm = FMath::Max(MaxMm, FVector::Dist(After.End.GetLocation(), Before.End.GetLocation()) * 10.);
				MaxLength = FMath::Max(MaxLength, FMath::Abs(After.Length() - Before.Length()));
				MaxAngle = FMath::Max(MaxAngle, FMath::Max3(
					Before.Upper.GetRotation().AngularDistance(After.Upper.GetRotation()),
					Before.Lower.GetRotation().AngularDistance(After.Lower.GetRotation()),
					Before.End.GetRotation().AngularDistance(After.End.GetRotation())));
				TestTrue(TEXT("Keep toe or shoulder"), Rig->Bone(Accessory, true).Equals(Keep, 1.e-4));
			}
			Rig->Match(L,true);
			// Exercise the same absolute transform path as the level editor. Setting raw
			// values directly skips the conversion from a layered gizmo to its channels.
			const FVector Root = Before.Upper.GetLocation();
			const FVector Axis = (Before.End.GetLocation() - Root).GetSafeNormal();
			const FVector Bend = Before.Bend(L.PoleDirection);
			for (int32 I = 1; I <= 6; ++I)
			{
				const FQuat Spin(Axis, .12 * I);
				const FTransform Goal(Spin * Before.End.GetRotation(), Root + Axis * Before.Length() * (.65 + .03 * I));
				const FTransform Pole(Root + Spin.RotateVector(Bend) * L.Length);
				const FRigControlModifiedContext Context(EControlRigSetKey::Never);
				TestTrue(TEXT("Move end pin"), Rig->SetControlGlobalTransform(L.Goal(), Goal, true, Context, true));
				TestTrue(TEXT("Move pole"), Rig->SetControlGlobalTransform(L.Pole(), Pole, true, Context, true));
				Rig->Evaluate_AnyThread();
				TestTrue(TEXT("Pin reads back in local space"), Rig->GetControlLocalTransform(L.Goal()).Equals(Goal, .0001));
				TestTrue(TEXT("Pole reads back in world space"), Rig->GetControlGlobalTransform(L.Pole()).Equals(Pole, .0001));
				TestTrue(TEXT("Pole steers bend"), Rig->ReadLimb(L).Bend(Bend).Equals(Spin.RotateVector(Bend), .0001));
				TestTrue(TEXT("Hand/foot pose under repeated drags"), Rig->Bone(L.End).Equals(Goal, .0001));
			}
			Rig->ResetPart(L.Part);
		}
		AddInfo(FString::Printf(TEXT("PoseLab match %s layered=%d peak %.6f mm, %.6f deg, length %.6f cm"),
			*Id.ToString(), bLayered, MaxMm, FMath::RadiansToDegrees(MaxAngle), MaxLength));
		TestTrue(TEXT("Match within 0.5 mm"), MaxMm <= .5);
		TestTrue(TEXT("Axial continuity"), FMath::RadiansToDegrees(MaxAngle) < .01);
		TestTrue(TEXT("No length drift"), MaxLength < .0001);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyStepTest, "Plugins.FullBodyRig.Pose.Platform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFullBodyStepTest::RunTest(const FString& Parameters)
{
	using Part = EFullBodyPart;
	for (const FName Id : { FName("Sphene"), FName("Yshtola") })
	for (const bool bLayered : {false, true})
	{
		auto* Rig = TestRig(*this, Id, bLayered);
		if (!Rig) return false;
		auto* Asset = NewObject<UFullBodyPoseAsset>();
		Rig->StepHeight = MakeShared<TAtomic<float>>(0.f);
		const auto& Right = *Rig->Profile->Limb(Part::RightLeg);
		const FTransform Foot = Rig->Bone(Right.End);
		const FTransform LeftFoot = Rig->Bone(TEXT("foot_l"));
		double PeakMm = 0.;
		for (const float Height : {10.f, 18.f, 25.f, 30.f, 18.f, 0.f})
		{
			Rig->StepHeight->Store(Height);
			Rig->Evaluate_AnyThread();
			const FVector Target = Foot.GetLocation() + FVector::UpVector * Height;
			PeakMm = FMath::Max(PeakMm, FVector::Distance(Target, Rig->Bone(Right.End).GetLocation())*10.);
			for (const auto Group : {Part::RightLeg, Part::LeftLeg})
			{
				const auto& Leg = *Rig->Profile->Limb(Group);
				Rig->Match(Leg, true);
				if (Height > 0.f && Group == Part::RightLeg)
				{
					FVector Pole = Rig->GetControlGlobalTransform(Leg.Pole()).GetLocation();
					Rig->SetGoal(Leg, Rig->Bone(Leg.End), Pole + FVector(8,0,0));
					Rig->Evaluate_AnyThread();
				}
				const FLimbPose P = Rig->ReadLimb(Leg);
				Rig->Match(Leg, false);
				TestTrue(TEXT("Knee after switch"), Rig->Bone(Leg.Lower).Equals(P.Lower, .001));
				TestTrue(TEXT("Ankle after switch"), Rig->Bone(Leg.End).Equals(P.End, .001));
			}
			const FTransform Spine = Rig->Bone(TEXT("spine_03"));
			TestTrue(TEXT("Capture platform pose"), Asset->Capture(Rig, Part::All));
			Rig->ResetPart(Part::All);
			TestTrue(TEXT("Apply platform pose"), Asset->Apply(Rig, Part::All, false, 1.f));
			TestTrue(TEXT("Balance applied once"), Rig->Bone(TEXT("spine_03")).Equals(Spine,.001));
			PeakMm = FMath::Max3(PeakMm, 10.*FVector::Distance(Target,Rig->Bone(Right.End).GetLocation()),
				10.*FVector::Distance(LeftFoot.GetLocation(),Rig->Bone(TEXT("foot_l")).GetLocation()));
		}
		AddInfo(FString::Printf(TEXT("PoseLab %s platform switches and reuse layered=%d peak %.6f mm"), *Id.ToString(),bLayered,PeakMm));
		TestTrue(TEXT("No double platform offset"), PeakMm <= .5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodyTransferTest, "Plugins.FullBodyRig.Pose.Transfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFullBodyTransferTest::RunTest(const FString& Parameters)
{
	using Part = EFullBodyPart;
	auto* A = TestRig(*this, TEXT("Sphene"), true);
	auto* B = TestRig(*this, TEXT("Yshtola"), true);
	if (!A || !B) return false;
	auto* Pose = NewObject<UFullBodyPoseAsset>();
	const auto& L = *A->Profile->Limb(Part::LeftLeg);
	const auto& R = *B->Profile->Limb(Part::RightLeg);
	A->Match(L,true);
	auto Goal = A->Bone(L.End);
	Goal.AddToTranslation(FVector(3,5,18));
	A->SetControlValue(L.Goal(),FEulerTransform(Goal),false);
	A->Evaluate_AnyThread();
	TestTrue(TEXT("Capture one leg"), Pose->Capture(A,Part::LeftLeg));
	const FTransform Keep = B->Bone(TEXT("foot_l"));
	const FTransform Start = B->Bone(R.End);
	TestFalse(TEXT("Empty mask"), Pose->Apply(B,Part::LeftArm,true,1));
	TestTrue(TEXT("Mirror and retarget"), Pose->Apply(B,Part::All,true,1));
	TestTrue(TEXT("Mirrored IK switch"), B->UsesIK(R));
	TestTrue(TEXT("Proportional step"), FMath::Abs((B->Bone(R.End).GetLocation().Z - Start.GetLocation().Z) - 18*R.Length/L.Length) < .5);
	TestTrue(TEXT("Opposite leg preserved"), B->Bone(TEXT("foot_l")).Equals(Keep,.0001));
	B->ResetPart(Part::RightLeg);
	TestTrue(TEXT("Blend half"), Pose->Apply(B,Part::RightLeg,true,.5));
	TestTrue(TEXT("Interpolated elevation"), FMath::IsNearlyEqual(B->Bone(R.End).GetLocation().Z, Start.GetLocation().Z+9*R.Length/L.Length,.3));
	const FTransform RightHand = A->Bone(TEXT("index_03_r"));
	const FTransform Index = A->Bone(TEXT("index_03_l"));
	A->SetGrip(true,1);
	TestTrue(TEXT("Left curl"), !A->Bone(TEXT("index_03_l")).Equals(Index,.1));
	TestTrue(TEXT("Right independent"), A->Bone(TEXT("index_03_r")).Equals(RightHand,.0001));
	A->SetGrip(true,0,TEXT("index"));
	TestTrue(TEXT("Individual finger"), A->Bone(TEXT("index_03_l")).Equals(Index,.001));
	Pose->Capture(A,Part::LeftHand);
	TestTrue(TEXT("Transfer hand"), Pose->Apply(B,Part::All,false,1));
	TestFalse(TEXT("Middle finger flexed"), B->Bone(TEXT("middle_02_l"),true).Equals(B->Profile->Joint(TEXT("middle_02_l"))->RestLocal,.01));
	return true;
}
#endif
#endif
