#pragma once

#include "CoreMinimal.h"
#include "FullBodyControlRig.h"
#include "UObject/StrongObjectPtr.h"
#include "FullBodyPoseSession.generated.h"

class ISequencer;
class UFullBodyRigComponent;
class UMovieSceneControlRigParameterTrack;
class ULevelSequence;

/** Sequencer's layered offset map is transient. Include panel edits in the editor transaction. */
UCLASS(Transient)
class UFullBodyPoseState : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY() TMap<FName,FRigControlValue> Values;
	TWeakObjectPtr<UFullBodyControlRig> Rig;
	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	void Capture();
	void OnManualInput(FName Control, const FRigControlValue& Value);
	virtual void PostEditUndo() override;
private:
	FGuid LastDrag;
};

class FFullBodyPoseSession
{
public:
	FFullBodyPoseSession();
	~FFullBodyPoseSession();
	static USkeletalMeshComponent* Selection();
	static ULevelSequence* CurrentSequence();
	static ULevelSequence* CreateSequence(const FString& Directory = TEXT("/Game/SenkaBanren/Demo/Rig/Poses"));
	bool Start(USkeletalMeshComponent* Component, bool bLayered);
	void Stop();
	void Check();
	bool Edit(const FString& Description, TFunctionRef<void(UFullBodyControlRig&)> Operation);
	void BeginGrip();
	void ChangeGrip(bool bLeft, FName Finger, float Value);
	void EndGrip();
	bool Switch(EFullBodyPart Part, bool bProtect);
	bool Insert(EFullBodyPart Part, bool bProtect = false);
	void Refresh();
	void Select(EFullBodyPart Part, FName Control = NAME_None);
	FString Status() const;
	bool Active() const { return Rig.IsValid() && Rig->Ready() && Surface.IsValid() && Mesh.IsValid(); }
	TWeakObjectPtr<UFullBodyControlRig> Rig;
	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	TWeakObjectPtr<UFullBodyRigComponent> Surface;
	TWeakObjectPtr<UMovieSceneControlRigParameterTrack> Track;
	TWeakPtr<ISequencer> Sequencer;
	FString Message;
	EFullBodyPart Group = EFullBodyPart::All;
private:
	TStrongObjectPtr<UFullBodyPoseState> State;
	bool bOldPostDisabled = false;
	bool bOldUpdate = false;
	bool bActivatedMode = false;
	bool bAddedRig = false;
	bool bEditing = false;
	float LastStepCm = 0.f;
	TUniquePtr<class FScopedTransaction> Gesture;
	FGuid Binding;
	bool Write(EFullBodyPart Part, bool bProtect);
	void Release(bool bEvaluate);
	void BeforePlay(bool bSimulate);
	void BeforeSave(UWorld* World, FObjectPreSaveContext Context);
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
};
