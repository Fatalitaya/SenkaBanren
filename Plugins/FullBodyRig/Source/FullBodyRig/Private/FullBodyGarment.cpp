#include "FullBodyControlRig.h"

namespace FullBodyRig
{
	// Work in the pelvis bind frame. Thigh twist must not turn a skirt around the leg.
	// X and Y describe the swing of the thigh. Z is the angular clearance needed by
	// the back panel as the boot comes up behind a bent knee.
	static FVector LegMotion(const UFullBodyControlRig& Rig, const FFullBodyLimb& Leg, FQuat Root)
	{
		const auto* Data = Rig.Profile.Get();
		const auto Pose = Rig.ReadLimb(Leg);
		const FVector Hip = Pose.Upper.GetLocation();
		const FVector Thigh = Root.UnrotateVector(Pose.Lower.GetLocation()-Hip);
		const FVector Initial = Data->Joint(Leg.Lower)->RestGlobal.GetLocation() - Data->Joint(Leg.Upper)->RestGlobal.GetLocation();
		const FVector Swing = FQuat::FindBetweenVectors(Initial,Thigh).ToRotationVector();
		const FVector Heel = Root.UnrotateVector(Pose.End.GetLocation()-Hip);
		const double Back = FMath::Max(0., -Heel.Y - 4.);
		const double Lift = FMath::Atan2(Back, FMath::Max(6., 5. - Heel.Z));
		return FVector(Swing.X,Swing.Y,Lift);
	}

	static FQuat PanelMotion(const FFullBodySkirtLink& Link, FVector Angles, float Follow)
	{
		const double Side = Left(Link.Leg) ? 1. : -1.;
		const double Front = Angles.X;
		const double Out = -Side * Angles.Y;
		const int32 I = Link.Segment;
		// Each result is a global direction in the pelvis frame. The second link lies
		// past the knee, so hanging cloth must turn back down even with a high thigh.
		const double Falloff[] = {1., .13, -.08};
		const double Wrap[] = {1., .47, .09};
		const double Back[] = {1.15, .88, .19};
		double X, Y;
		if (Link.Panel == EFullBodyPanel::Front)
		{
			X = Front * (Front > 0 ? .99 : .20) * Falloff[I];
			Y = Out * (Out > 0 ? .54 : .16) * Wrap[I];
		}
		else if (Link.Panel == EFullBodyPanel::Side)
		{
			X = Front * (Front > 0 ? .34 : .44) * Wrap[I];
			Y = Out * (Out > 0 ? .84 : .12) * Wrap[I];
		}
		else
		{
			X = FMath::Min(FMath::Min(0.,Front) * .95 * Wrap[I], -Angles.Z * Back[I]);
			Y = Out * (Out > 0 ? .47 : .12) * Wrap[I];
		}
		const FVector Rotation = FVector(X,-Y*Side,0) * Follow;
		return FQuat::MakeFromRotationVector(Rotation.GetClampedToMaxSize(2.26));
	}
}

void UFullBodyControlRig::CaptureGarment()
{
	const FQuat Base = Profile->Joint(TEXT("pelvis"))->RestGlobal.GetRotation();
	const FQuat Root = Bone(TEXT("pelvis")).GetRotation()*Base.Inverse();
	for (const auto& L : Profile->Limbs)
		if (!L.IsArm()) InputLegs.Add(L.Part,FullBodyRig::LegMotion(*this,L,Root));
	for (const auto& Link : Profile->Skirt) InputPanels.Add(Link.Bone,Root.Inverse()*Bone(Link.Bone).GetRotation());
}

void UFullBodyControlRig::Drape()
{
	if (Profile->Skirt.IsEmpty()) return;
	const FQuat Base = Profile->Joint(TEXT("pelvis"))->RestGlobal.GetRotation();
	const FQuat Root = Bone(TEXT("pelvis")).GetRotation()*Base.Inverse();
	FVector Motion[2]{FVector::ZeroVector,FVector::ZeroVector};
	for (const auto& L : Profile->Limbs)
		if (!L.IsArm()) Motion[int32(FullBodyRig::Left(L.Part))] = FullBodyRig::LegMotion(*this,L,Root);
	for (const auto& Link : Profile->Skirt)
	{
		const auto Key = FRigElementKey(Link.Bone,ERigElementType::Bone);
		const FQuat* Source = IsAdditive() ? InputPanels.Find(Link.Bone) : nullptr;
		FQuat Rotation = Source ? *Source : Link.RestGlobal.GetRotation();
		if (bSolveHelpers)
		{
			const FQuat Current = FullBodyRig::PanelMotion(Link, Motion[int32(FullBodyRig::Left(Link.Leg))], Profile->SkirtFollow);
			const FQuat Previous = Source ? FullBodyRig::PanelMotion(Link, InputLegs.FindRef(Link.Leg), Profile->SkirtFollow) : FQuat::Identity;
			// Apply only the edit relative to the animated leg. Existing cloth keys remain the base.
			Rotation = Current * Previous.Inverse() * Rotation;
		}
		FTransform Panel = GetHierarchy()->GetGlobalTransform(Key);
		Panel.SetRotation((Root * Rotation).GetNormalized());
		GetHierarchy()->SetGlobalTransform(Key,Panel);
	}
}
