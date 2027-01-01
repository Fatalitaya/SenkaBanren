#pragma once

#include "CoreMinimal.h"

class UAdventureChapter;
class UAdventureProgress;
struct FAdventureState;

namespace AdventureRoutes
{
	enum class ETrail : uint8 { Unknown, Explored, Current };

	struct FLink
	{
		int32 Target;
		ETrail Trail;
	};

	struct FNode
	{
		FName Id;
		FString Title;
		FString Type;
		FString Caption;
		TArray<FLink> Links;
		ETrail Trail = ETrail::Unknown;
		bool bReplay = false;
		FVector2f Position = FVector2f::ZeroVector;
	};

	struct FChart
	{
		TArray<FNode> Nodes;
		int32 Current = INDEX_NONE;
		int32 Endings = 0;
		int32 Unlocked = 0;
	};

	FChart Build(const UAdventureChapter& Chapter, const UAdventureProgress& Progress, const FAdventureState* Run);
}
