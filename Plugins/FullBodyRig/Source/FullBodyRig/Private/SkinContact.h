#pragma once

#include "FullBodyRigComponent.h"

namespace FullBodyRig
{
	/** One pose only. Never feed a corrected pose back as the next frame's input. */
	struct FSkinSurface
	{
		TConstArrayView<FVector> Rest;
		TConstArrayView<uint32> Indices;
		TConstArrayView<FColor> Materials;
		TArray<FVector>& Positions;
		TArray<FVector>& Normals;
		TConstArrayView<EFullBodyZone> Zones = {};
		TConstArrayView<FIntPoint> Seams = {};
		bool bFullInspection = false;

		void Solve(TConstArrayView<FFullBodyContact> Probes, bool bSelfContact, double LimitCm);
		void UpdateNormals();

	private:
		void SolveSelfContact(TArray<FVector>& Offsets, double Radius) const;
	};
}
