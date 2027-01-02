#include "FullBodyRigAuthoring.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "FullBodyControlRig.h"
#include "FullBodyPoseAsset.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "UObject/SavePackage.h"

using namespace FullBodyRig;

UMovieSceneControlRigParameterTrack* UFullBodyRigAuthoring::AddTrack(ULevelSequence* Sequence, FGuid Binding,
	USkeletalMeshComponent* Mesh, UFullBodyRigProfile* Profile, bool bLayered)
{
	UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Scene || Scene->IsReadOnly() || !Scene->FindBinding(Binding) || !Mesh || !Profile) return nullptr;
	for (UMovieSceneTrack* T : Scene->FindBinding(Binding)->GetTracks())
	{
		auto* Existing = Cast<UMovieSceneControlRigParameterTrack>(T);
		auto* Rig = Existing ? Cast<UFullBodyControlRig>(Existing->GetControlRig()) : nullptr;
		if (Rig && Rig->Profile == Profile && Rig->IsAdditive() == bLayered)
		{
			if (!Rig->Ready()) Rig->Initialize();
			return Rig->Ready() ? Existing : nullptr;
		}
	}

	Scene->Modify();
	auto* Track = Cast<UMovieSceneControlRigParameterTrack>(Scene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass(), Binding));
	if (!Track) return nullptr;
	auto* Rig = UFullBodyControlRig::Create(Track, Mesh, Profile, bLayered);
	if (!Rig)
	{
		Scene->RemoveTrack(*Track);
		return nullptr;
	}
	Track->Modify();
	Track->SetTrackName(FName(*(Profile->Character.ToString() + (bLayered ? TEXT("_PoseLayer") : TEXT("_Pose")))));
	Track->SetDisplayName(FText::FromString(bLayered ? TEXT("全身摆姿 · 叠加") : TEXT("全身摆姿 · 静止")));
	UMovieSceneSection* Section = Track->CreateControlRigSection(0, Rig, true);
	Section->SetCompletionMode(EMovieSceneCompletionMode::RestoreState);
	Section->GetChannelProxy();
	return Track;
}

bool UFullBodyRigAuthoring::Key(UMovieSceneControlRigParameterSection* Section, UFullBodyControlRig* Rig,
	EFullBodyPart Part, FFrameNumber Time, TOptional<FFrameNumber> Protect)
{
	if (!Section || !Rig || !Rig->Ready() || Section->GetControlRig() != Rig || Section->IsLocked() ||
		!Section->GetRange().Contains(Time)) return false;
	const TArray<FName> Controls = Rig->Controls(Part);
	// An older profile can load with missing channels. Reject the request
	// before changing any of its remaining keys, including protection keys.
	TSet<FName> Pending;
	for (const auto Name : Controls) Pending.Add(Name);
	auto Check = [&](const auto& Curves)
	{
		for (const auto& Curve : Curves)
		{
			if (!Controls.Contains(Curve.ParameterName)) continue;
			if (!Rig->FindControl(Curve.ParameterName) || !Pending.Remove(Curve.ParameterName)) return false;
		}
		return true;
	};
	if (Pending.IsEmpty() || !Check(Section->GetBoolParameterNamesAndCurves()) ||
		!Check(Section->GetScalarParameterNamesAndCurves()) || !Check(Section->GetTransformParameterNamesAndCurves()) ||
		!Pending.IsEmpty() || !Section->TryModify()) return false;
	// Protect the *evaluated old channel*, in tick resolution, before changing its interpolation.
	// Never touch an existing key at the preceding display frame.
	auto WriteFloat = [Protect,Time](FMovieSceneFloatChannel& Channel, float Value, bool bAngle = false)
	{
		float Prior = 0;
		if (Protect && Channel.GetData().FindKey(Protect.GetValue()) == INDEX_NONE && Channel.Evaluate(Protect.GetValue(), Prior))
		{
			FMovieSceneFloatValue Guard(Prior);
			Guard.InterpMode = RCIM_Linear;
			Channel.GetData().UpdateOrAddKey(Protect.GetValue(), Guard);
		}
		if (bAngle && Channel.Evaluate(Time, Prior)) Value = Prior + FMath::UnwindDegrees(Value - Prior);
		FMovieSceneFloatValue KeyValue(Value);
		KeyValue.InterpMode = RCIM_Linear;
		Channel.GetData().UpdateOrAddKey(Time, KeyValue);
	};
	int32 Num = 0;
	for (auto& Curve : Section->GetBoolParameterNamesAndCurves())
	{
		if (!Controls.Contains(Curve.ParameterName)) continue;
		auto& Channel = Curve.ParameterCurve;
		bool Before = false;
		if (Protect && Channel.GetData().FindKey(Protect.GetValue()) == INDEX_NONE && Channel.Evaluate(Protect.GetValue(), Before))
			Channel.GetData().UpdateOrAddKey(Protect.GetValue(), Before);
		Channel.GetData().UpdateOrAddKey(Time, Rig->GetControlValue(Curve.ParameterName).Get<bool>());
		++Num;
	}
	for (auto& Curve : Section->GetScalarParameterNamesAndCurves())
	{
		if (!Controls.Contains(Curve.ParameterName)) continue;
		WriteFloat(Curve.ParameterCurve, Rig->GetControlValue(Curve.ParameterName).Get<float>());
		++Num;
	}
	for (auto& Curve : Section->GetTransformParameterNamesAndCurves())
	{
		if (!Controls.Contains(Curve.ParameterName)) continue;
		const FTransform Local = Rig->ChannelValue(Curve.ParameterName).GetAsTransform(ERigControlType::EulerTransform, ERigControlAxis::X);
		const FVector Euler = Local.GetRotation().Euler();
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			WriteFloat(Curve.Translation[Axis], Local.GetLocation()[Axis]);
			WriteFloat(Curve.Rotation[Axis], Euler[Axis], true);
			WriteFloat(Curve.Scale[Axis], Local.GetScale3D()[Axis]);
		}
		++Num;
	}
	Section->MarkAsChanged();
	return Num == Controls.Num();
}

UFullBodyPoseAsset* UFullBodyRigAuthoring::SavePose(UFullBodyControlRig* Rig, EFullBodyPart Part, const FString& BaseName,
	const FString& Directory)
{
	if (!Rig || !Rig->Ready()) return nullptr;
	FString PackageName, Name;
	FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(Directory / BaseName, TEXT(""), PackageName, Name);
	UPackage* Package = CreatePackage(*PackageName);
	UFullBodyPoseAsset* Pose = NewObject<UFullBodyPoseAsset>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
	if (!Pose->Capture(Rig, Part)) return nullptr;
	FAssetRegistryModule::AssetCreated(Pose);
	Pose->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const FString Path = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
	return UPackage::SavePackage(Package, Pose, *Path, Args) ? Pose : nullptr;
}

bool UFullBodyRigAuthoring::AddExample(ULevelSequence* Sequence, FGuid Binding, USkeletalMeshComponent* Mesh, bool bSavePoses)
{
	using Part = EFullBodyPart;
	UFullBodyRigProfile* Profile = Mesh ? UFullBodyRigProfile::FindForMesh(Mesh->GetSkeletalMeshAsset()) : nullptr;
	auto* Track = AddTrack(Sequence, Binding, Mesh, Profile, true);
	if (!Track || Track->GetAllSections().Num() != 1) return false;
	auto* Section = CastChecked<UMovieSceneControlRigParameterSection>(Track->GetAllSections()[0]);
	auto* Rig = CastChecked<UFullBodyControlRig>(Track->GetControlRig());
	const bool bLeft = Profile->Character == TEXT("Sphene");
	const auto& Arm = *Profile->Limb(bLeft ? Part::LeftArm : Part::RightArm);
	Rig->Match(Arm, true);
	const FTransform Start = Rig->Bone(Arm.End);
	const FVector Pole = Rig->GetControlGlobalTransform(Arm.Pole()).GetLocation();
	const auto* Scene = Sequence->GetMovieScene();
	for (int32 Frame : {0, 24, 48, 72, 96})
	{
		const double T = 1. - FMath::Abs(48 - Frame)/48.;
		FTransform Goal = Start;
		const double Sign = bLeft ? 1. : -1.;
		Goal.AddToTranslation(FVector(-Sign * 18., 24., 33.) * T);
		Goal.SetRotation(FQuat(FVector::RightVector, -Sign * T * .95) * Start.GetRotation());
		Rig->SetGoal(Arm, Goal, Pole + FVector(0, 12., -10.) * T);
		Rig->SetGrip(bLeft, T);
		const auto Tick = FFrameRate::TransformTime(FFrameTime(Frame), Scene->GetDisplayRate(), Scene->GetTickResolution()).RoundToFrame();
		if (!Key(Section, Rig, Arm.Part, Tick) || !Key(Section, Rig, bLeft ? Part::LeftHand : Part::RightHand, Tick)) return false;
		const bool bRefresh = !bSavePoses && IsRunningCommandlet() && FParse::Param(FCommandLine::Get(), TEXT("PoseLabRefreshPresets")) &&
			Sequence->GetPackage()->GetName() == TEXT("/Game/SenkaBanren/Demo/Rig/Stage/LS_PoseLab");
		if (Frame == 48 && (bSavePoses || bRefresh))
		{
			const FString Prefix = TEXT("Pose_") + Profile->Character.ToString();
			auto Sample = [&](Part Region, const FString& Name)
			{
				if (bSavePoses) return SavePose(Rig, Region, Name) != nullptr;
				if (!bLeft && Profile->Character != TEXT("Yshtola")) return false;
				const FString Package = TEXT("/Game/SenkaBanren/Demo/Rig/Poses/") + Name;
				auto* Pose = LoadObject<UFullBodyPoseAsset>(nullptr, *(Package+TEXT(".")+Name));
				if (!Pose || Pose->GetPackage()->GetName() != Package || Pose->SourceCharacter != Profile->Character ||
					Pose->Region != Region || !Pose->Capture(Rig, Region)) return false;
				FSavePackageArgs Args;
				Args.TopLevelFlags = RF_Public | RF_Standalone;
				const FString Path = FPackageName::LongPackageNameToFilename(Package, FPackageName::GetAssetPackageExtension());
				return UPackage::SavePackage(Pose->GetPackage(), Pose, *Path, Args);
			};
			if (!Sample(Part::All, Prefix + TEXT("_Reach")) ||
				!Sample(bLeft ? Part::LeftHand : Part::RightHand, Prefix + TEXT("_Fist"))) return false;
		}
	}
	return true;
}
