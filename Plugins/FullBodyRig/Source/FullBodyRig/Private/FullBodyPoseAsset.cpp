#include "FullBodyPoseAsset.h"
#include "FullBodyControlRig.h"

namespace FullBodyRig
{
	// Reflect across the character's sagittal plane. A quaternion vector is an axial vector.
	static FQuat Reflect(FQuat Q) { return FQuat(Q.X, -Q.Y, -Q.Z, Q.W); }
	static FVector Reflect(FVector V) { return FVector(-V.X, V.Y, V.Z); }

	static FQuat ParentMotion(const UFullBodyControlRig* Rig, const FFullBodyJoint& J)
	{
		const FQuat Ref = J.RestGlobal.GetRotation() * J.RestLocal.GetRotation().Inverse();
		return (Rig->Bone(J.Id).GetRotation() * Rig->Bone(J.Id, true).GetRotation().Inverse() * Ref.Inverse()).GetNormalized();
	}
}

bool UFullBodyPoseAsset::Capture(const UFullBodyControlRig* Rig, EFullBodyPart Part)
{
	using namespace FullBodyRig;
	if (!Rig || !Rig->Ready()) return false;
	SourceCharacter = Rig->Profile->Character;
	Region = Part;
	Rotations.Reset();
	Goals.Reset();
	PelvisOffset = FVector::ZeroVector;
	for (const FFullBodyJoint& J : Rig->Profile->Joints)
	{
		if (Part != EFullBodyPart::All && Part != J.Part) continue;
		const FTransform Local = Rig->Bone(J.Id, true);
		const FQuat Bind = J.RestGlobal.GetRotation();
		const FQuat Delta = J.RestLocal.GetRotation().Inverse() * Local.GetRotation();
		Rotations.Add(J.Id, (Bind * Delta * Bind.Inverse()).GetNormalized());
		if (J.Id == TEXT("pelvis"))
		{
			PelvisOffset = (Local.GetLocation() - J.RestLocal.GetLocation()) / Rig->Profile->Limb(EFullBodyPart::LeftLeg)->Length;
		}
	}
	for (const FFullBodyLimb& L : Rig->Profile->Limbs)
	{
		if (Part != EFullBodyPart::All && Part != L.Part) continue;
		const FLimbPose Pose = Rig->ReadLimb(L);
		const FQuat Parent = ParentMotion(Rig, *Rig->Profile->Joint(L.Upper));
		auto& G = Goals.Add(L.Part);
		G.bIK = Rig->UsesIK(L);
		const FVector Pole = G.bIK ? Rig->GetControlGlobalTransform(L.Pole()).GetLocation() :
			Pose.Lower.GetLocation() + Pose.Bend(L.PoleDirection) * (L.Length * .55);
		G.Pole = Parent.UnrotateVector(Pole - Pose.Upper.GetLocation()) / L.Length;
		G.Offset = Parent.UnrotateVector(Pose.End.GetLocation() - Pose.Upper.GetLocation()) / L.Length;
		G.Rotation = (Parent.Inverse() * Pose.End.GetRotation() * Rig->Profile->Joint(L.End)->RestGlobal.GetRotation().Inverse()).GetNormalized();
	}
	return !Rotations.IsEmpty();
}

bool UFullBodyPoseAsset::Apply(UFullBodyControlRig* Rig, EFullBodyPart Mask, bool bMirror, float Alpha) const
{
	using namespace FullBodyRig;
	if (!Rig || !Rig->Ready() || Rotations.IsEmpty() || Alpha <= 0) return false;
	const double T = FMath::Clamp(double(Alpha), 0., 1.);
	auto Selected = [&](EFullBodyPart Part)
	{
		return (Mask == EFullBodyPart::All || Part == Mask) &&
			(Region == EFullBodyPart::All || Part == (bMirror ? MirrorPart(Region) : Region));
	};
	bool bChanged = false;
	TMap<EFullBodyPart, FLimbPose> Before;
	for (const FFullBodyLimb& L : Rig->Profile->Limbs)
	{
		if (!Selected(L.Part)) continue;
		Before.Add(L.Part, Rig->ReadLimb(L));
		Rig->SetControlValue(L.Switch(), false, false);
	}
	// Capture hands from their evaluated local rotations, including individual finger overrides.
	// Transfer that result once without applying the grip preset a second time.
	for (bool bLeft : {true,false})
	{
		if (!Selected(bLeft ? EFullBodyPart::LeftHand : EFullBodyPart::RightHand)) continue;
		Rig->SetControlValue(Grip(bLeft), -1.f, false);
		for (FName Finger : Fingers()) Rig->SetControlValue(Grip(bLeft, Finger), -1.f, false);
	}
	for (const FFullBodyJoint& J : Rig->Profile->Joints)
	{
		if (!Selected(J.Part)) continue;
		const FQuat* Stored = Rotations.Find(bMirror ? MirrorName(J.Id) : J.Id);
		if (!Stored) continue;
		const FQuat Bind = J.RestGlobal.GetRotation();
		FTransform Local = Rig->Bone(J.Id, true);
		const FQuat Target = J.RestLocal.GetRotation() * Bind.Inverse() * (bMirror ? Reflect(*Stored) : *Stored) * Bind;
		Local.SetRotation(FQuat::Slerp(Local.GetRotation(), Target, T));
		if (J.Id == TEXT("pelvis"))
		{
			Rig->RecordStepHeight(J.Part);
			const FVector Offset = (bMirror ? Reflect(PelvisOffset) : PelvisOffset) * Rig->Profile->Limb(EFullBodyPart::LeftLeg)->Length;
			Local.SetLocation(FMath::Lerp(Local.GetLocation(), J.RestLocal.GetLocation() + Offset, T));
		}
		Rig->SetDesiredLocal(J, Local);
		bChanged = true;
	}
	if (!bChanged) return false;
	for (const auto& L : Rig->Profile->Limbs)
		if (!L.IsArm() && Selected(L.Part)) Rig->RecordStepHeight(L.Part);
	Rig->Evaluate_AnyThread();

	// Resolve the normalized pin after the new torso, clavicles and pelvis are in place.
	for (const FFullBodyLimb& L : Rig->Profile->Limbs)
	{
		const auto* G = Goals.Find(bMirror ? MirrorPart(L.Part) : L.Part);
		if (!Selected(L.Part) || !G || !G->bIK) continue;
		const FLimbPose& Old = Before.FindChecked(L.Part);
		const FQuat Parent = ParentMotion(Rig, *Rig->Profile->Joint(L.Upper));
		const FVector Origin = Rig->Bone(L.Upper).GetLocation();
		auto Denormalize = [&](FVector V) { return Origin + Parent.RotateVector(bMirror ? Reflect(V) : V) * L.Length; };
		const FQuat Rotation = Parent * (bMirror ? Reflect(G->Rotation) : G->Rotation) * Rig->Profile->Joint(L.End)->RestGlobal.GetRotation();
		const FTransform Goal(FQuat::Slerp(Old.End.GetRotation(), Rotation, T),
			FMath::Lerp(Old.End.GetLocation(), Denormalize(G->Offset), T));
		const FVector OldPole = Old.Lower.GetLocation() + Old.Bend(L.PoleDirection) * (L.Length * .55);
		Rig->SetGoal(L, Goal, FMath::Lerp(OldPole, Denormalize(G->Pole), T));
		Rig->SetControlValue(L.Switch(), true, false);
	}
	Rig->Evaluate_AnyThread();
	return true;
}
