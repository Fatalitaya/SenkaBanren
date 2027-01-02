#include "FullBodyRigAuthoring.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "FullBodyControlRig.h"
#include "FullBodyRigProfile.h"
#include "UObject/Package.h"

UFullBodyRigProfile* UFullBodyRigAuthoring::BakeProfile(USkeletalMesh* Mesh, FName Character)
{
	if (!Mesh || (Character != TEXT("Sphene") && Character != TEXT("Yshtola"))) return nullptr;
	const FString Path = UFullBodyRigProfile::AssetPath(Character);
	const FString PackageName = FPackageName::ObjectPathToPackageName(Path);
	UPackage* Package = CreatePackage(*PackageName);
	Package->FullyLoad();
	UFullBodyRigProfile* Profile = FindObject<UFullBodyRigProfile>(nullptr, *Path);
	const bool bCreate = Profile == nullptr;
	if (!Profile)
	{
		Profile = NewObject<UFullBodyRigProfile>(Package, FName(*FPackageName::ObjectPathToObjectName(Path)),
			RF_Public | RF_Standalone | RF_Transactional);
	}
	Profile->Modify();
	FString Error;
	if (!Profile->Calibrate(Mesh, Character, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("FullBodyRig %s · %s"), *Character.ToString(), *Error);
		return nullptr;
	}
	if (!Profile->Definition || !Profile->Definition->GetEditorOnlyData())
	{
		auto* Definition = Profile->Definition ? Profile->Definition.Get() :
			NewObject<UFullBodyRigDefinition>(Profile, TEXT("ControlRig"), RF_Public | RF_Transactional);
		Definition->Initialize(UFullBodyRigEditorData::StaticClass());
		Definition->SetHierarchy(NewObject<URigHierarchy>(Definition, TEXT("Hierarchy")));
		Definition->SetSupportsControls(true);
		Definition->SetSupportsInversion(true);
		Definition->SetExposesAnimatableControls(true);
		Definition->SetPreviewSkeletalMesh(Mesh);
		Definition->GetShapeLibraries().Reset();
		Definition->GetShapeLibraries().Emplace(FSoftObjectPath(TEXT("/ControlRig/Controls/DefaultGizmoLibrary.DefaultGizmoLibrary")));
		Profile->Definition = Definition;
	}
	if (bCreate) FAssetRegistryModule::AssetCreated(Profile);
	Profile->MarkPackageDirty();
	UE_LOG(LogTemp, Display, TEXT("FullBodyRig %s · %d vertices, %d joints, %d helpers, %d morphs, %d corrective regions"),
		*Character.ToString(), Profile->Zones.Num(), Profile->Joints.Num(), Profile->Helpers.Num(),
		Profile->Morphs.Num(), Profile->Correctives.Num());
	for (const auto& Joint : Profile->Joints)
	{
		UE_LOG(LogTemp, Display, TEXT("RigBind %s %s %s"), *Character.ToString(), *Joint.Id.ToString(), *Joint.RestGlobal.ToString());
	}
	return Profile;
}
