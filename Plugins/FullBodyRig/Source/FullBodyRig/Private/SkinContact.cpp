#include "SkinContact.h"

float FJointCorrective::Weight(const FVector& A, const FVector& B, const FVector& C) const
{
	const FVector Upper = (B - A).GetSafeNormal();
	const FVector Lower = (C - B).GetSafeNormal();
	if (Upper.IsZero() || Lower.IsZero() || StartDegrees >= FullDegrees)
	{
		return 0.f;
	}
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Upper, Lower), -1., 1.)));
	return FMath::SmoothStep(StartDegrees, FullDegrees, Angle);
}

namespace FullBodyRig
{
	static bool IsDigit(EFullBodyZone Zone)
	{
		using Z = EFullBodyZone;
		return Zone == Z::FingersL || Zone == Z::FingersR || Zone == Z::ThumbL || Zone == Z::ThumbR;
	}

	// Test only anatomically relevant, non-neighbouring pairs while editing.
	// The full pass adds hair, cape, tail and the other non-adjacent contacts.
	static bool ContactPair(EFullBodyZone A, EFullBodyZone B, bool bFull)
	{
		using Z = EFullBodyZone;
		if (A == B || A == Z::Other || B == Z::Other) return false;
		auto Pair = [](Z X, Z Y)
		{
			const bool bHand = X == Z::PalmL || X == Z::PalmR || IsDigit(X);
			if (bHand) return Y != Z::Hair && Y != Z::Tail;
			if (X == Z::Skirt) return Y == Z::CalfL || Y == Z::CalfR || Y == Z::BootL || Y == Z::BootR;
			if (X == Z::ForearmL || X == Z::ForearmR || X == Z::SleeveL || X == Z::SleeveR)
				return Y == Z::Trunk || Y == Z::UpperArmL || Y == Z::UpperArmR || Y == Z::ForearmL || Y == Z::ForearmR;
			if (X == Z::ThighL || X == Z::ThighR)
				return Y == Z::CalfL || Y == Z::CalfR || Y == Z::Trunk || Y == Z::ThighL || Y == Z::ThighR;
			return false;
		};
		return bFull || Pair(A,B) || Pair(B,A);
	}

	void FSkinSurface::UpdateNormals()
	{
		Normals.Init(FVector::ZeroVector, Positions.Num());
		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			const int32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
			const FVector Face = FVector::CrossProduct(Positions[C] - Positions[A], Positions[B] - Positions[A]);
			Normals[A] += Face;
			Normals[B] += Face;
			Normals[C] += Face;
		}
		for (FVector& Normal : Normals)
		{
			Normal.Normalize();
		}
	}

	void FSkinSurface::SolveSelfContact(TArray<FVector>& Offsets, double Radius) const
	{
		const bool bMasked = Zones.Num() == Positions.Num();
		constexpr int32 Count = int32(EFullBodyZone::Count);
		static_assert(Count < 32);
		uint32 Pairs[Count]{};
		FBox Bounds[Count];
		FBox Active[Count];
		if (bMasked)
		{
			for (int32 I = 0; I < Count; ++I)
			{
				Bounds[I].Init();
				Active[I].Init();
			}
			for (int32 V = 0; V < Positions.Num(); ++V) Bounds[int32(Zones[V])] += Positions[V];
			for (int32 I = 0; I < Count; ++I)
			for (int32 J = I + 1; J < Count; ++J)
			{
				if (!Bounds[I].IsValid || !Bounds[J].IsValid || !Bounds[I].Intersect(Bounds[J]) ||
					!ContactPair(EFullBodyZone(I), EFullBodyZone(J), bFullInspection)) continue;
				Pairs[I] |= 1u << J;
				Pairs[J] |= 1u << I;
				const FBox Overlap = Bounds[I].Overlap(Bounds[J]).ExpandBy(Radius);
				Active[I] += Overlap;
				Active[J] += Overlap;
			}
		}
		// Bin vertices rather than triangles. Each triangle queries only its expanded bounds.
		const double CellSize = FMath::Max(2.0 * Radius, 1.0);
		const FVector Origin = Positions.IsEmpty() ? FVector::ZeroVector : Positions[0];
		auto Cell = [CellSize,Origin](FVector P)
		{
			P -= Origin;
			return FIntVector(FMath::FloorToInt32(P.X / CellSize), FMath::FloorToInt32(P.Y / CellSize),
				FMath::FloorToInt32(P.Z / CellSize));
		};
		// Keep each bucket in one contiguous allocation. The region mask lets a
		// face skip a dense cell containing only its own shell (e.g. eyes or hair).
		struct FBucket { int32 Head = INDEX_NONE; uint32 Regions = 0; };
		struct FEntry { FIntVector Key; int32 Next; };
		const uint32 NumBuckets = FMath::RoundUpToPowerOfTwo(FMath::Max(256,Positions.Num()*4));
		TArray<FBucket> Grid;
		TArray<FEntry> Entries;
		Grid.SetNum(NumBuckets);
		Entries.SetNumUninitialized(Positions.Num());
		auto Bucket = [NumBuckets](FIntVector P)
		{
			return ((uint32(P.X)*73856093u) ^ (uint32(P.Y)*19349663u) ^ (uint32(P.Z)*83492791u)) & (NumBuckets-1);
		};
		bool bAny = false;
		for (int32 V = 0; V < Positions.Num(); ++V)
		{
			if (bMasked && (!Pairs[int32(Zones[V])] || !Active[int32(Zones[V])].IsInsideOrOn(Positions[V]))) continue;
			const FIntVector Key = Cell(Positions[V]);
			FBucket& Entry = Grid[Bucket(Key)];
			Entries[V] = {Key, Entry.Head};
			Entry.Head = V;
			Entry.Regions |= bMasked ? 1u << uint32(Zones[V]) : 1u;
			bAny = true;
		}
		if (!bAny) return;
		// A moving point regularly falls into two faces around an edge. Blending
		// their pressure avoids alternating between normals as their depths cross.
		TArray<double> Weights;
		TArray<uint32> CandidateZones;
		uint32 Touching[Count]{};
		if (bMasked)
		{
			Weights.Init(0.,Positions.Num());
			CandidateZones.Init(0,Positions.Num());
		}

		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			const int32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
			const FVector& P = Positions[A];
			const FVector& Q = Positions[B];
			const FVector& R = Positions[C];
			const int32 Region = bMasked ? int32(Zones[A] == Zones[B] || Zones[A] == Zones[C] ? Zones[A] : Zones[B]) : 0;
			if (bMasked && (!Pairs[Region] || !Active[Region].Intersect(FBox(P.ComponentMin(Q).ComponentMin(R), P.ComponentMax(Q).ComponentMax(R))))) continue;
			const FVector N = FVector::CrossProduct(R - P, Q - P).GetSafeNormal();
			if (N.IsZero())
			{
				continue;
			}
			const FIntVector Min = Cell(P.ComponentMin(Q).ComponentMin(R) - FVector(Radius));
			const FIntVector Max = Cell(P.ComponentMax(Q).ComponentMax(R) + FVector(Radius));
			auto TestVertex = [&](int32 V)
			{
				if (bMasked && !(Pairs[Region] & (1u << uint32(Zones[V])))) return;
				const double Opposition = -FVector::DotProduct(Normals[V], N);
				if (V == A || V == B || V == C || Opposition <= .1)
				{
					return;
				}
				const double Depth = FVector::DotProduct(P - Positions[V], N);
				if (Depth <= 0 || Depth > Radius)
				{
					return;
				}
				const FVector Projected = Positions[V] + Depth * N;
				const FVector Edge = FMath::ClosestPointOnTriangleToPoint(Projected, P, Q, R)-Projected;
				const double Support = FMath::Min(Depth*.8, Radius*.42);
				if (bMasked ? Edge.SizeSquared() >= Support*Support : !Edge.IsNearlyZero(.01)) return;
				// Reject local folds and duplicated render vertices at UV seams.
				const FVector RestPoint = FMath::ClosestPointOnTriangleToPoint(Rest[V], Rest[A], Rest[B], Rest[C]);
				const bool bDigit = bMasked && (IsDigit(Zones[V]) || IsDigit(EFullBodyZone(Region)));
				const double Local = bDigit ? .55 : Radius;
				const double RestSq = FVector::DistSquared(RestPoint, Rest[V]);
				if (RestSq < Local*Local || (bDigit && Depth > .65))
				{
					return;
				}
				// Let a pliable surface take most of the travel against a rigid boot.
				const double Share = Materials.IsEmpty() ? .5 : .5 + .5 * Materials[A].R / 255.;
				// Fade at the search boundary instead of switching pressure in one
				// sample when a deeply crossed surface leaves the local query.
				const double Range = bDigit ? FMath::Min(.65, Radius) : Radius;
				if (bMasked)
				{
					const double Pressure = FMath::SmoothStep(.1,.55,Opposition) *
						(1. - FMath::SmoothStep(Range*.60,Range,Depth)) *
						FMath::SmoothStep(Local*Local,Local*Local*1.65,RestSq) *
						(1. - FMath::SmoothStep(0.,Support*Support,Edge.SizeSquared()));
					const double Travel = Depth * Share * Pressure;
					if (Travel <= UE_SMALL_NUMBER) return;
					const uint32 Zone = uint32(Zones[V]);
					CandidateZones[V] |= 1u << Region;
					if (Edge.IsNearlyZero(.0001))
					{
						// A tangent extension can soften an existing patch, but cannot
						// establish contact before a point reaches an actual triangle.
						Touching[Zone] |= 1u << Region;
						Touching[Region] |= 1u << Zone;
					}
					const double W = FMath::Square(Travel);
					Offsets[V] += (N - Normals[V]*.65).GetSafeNormal() * (Travel * W);
					Weights[V] += W;
				}
				else if (Offsets[V].SizeSquared() < FMath::Square(Depth * Share))
					Offsets[V] = N * (Depth * Share);
			};
			const FIntVector Span = Max - Min + FIntVector(1);
			if (double(Span.X) * Span.Y * Span.Z > Positions.Num())
			{
				for (int32 V = 0; V < Positions.Num(); ++V)
				{
					TestVertex(V);
				}
				continue;
			}
			for (int32 X = Min.X; X <= Max.X; ++X)
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			for (int32 Z = Min.Z; Z <= Max.Z; ++Z)
			{
				const FIntVector Key(X, Y, Z);
				const FBucket& Entry = Grid[Bucket(Key)];
				if (!(Entry.Regions & (bMasked ? Pairs[Region] : 1u))) continue;
				for (int32 V = Entry.Head; V != INDEX_NONE; V = Entries[V].Next)
				{
					if (Entries[V].Key == Key) TestVertex(V);
				}
			}
		}
		for (int32 V = 0; V < Weights.Num(); ++V)
		{
			if (Weights[V] <= 0.) continue;
			if (CandidateZones[V] & Touching[uint32(Zones[V])])
				Offsets[V] /= FMath::Max(Weights[V],1.e-8);
			else Offsets[V] = FVector::ZeroVector;
		}
	}

	void FSkinSurface::Solve(TConstArrayView<FFullBodyContact> Probes, bool bSelfContact, double LimitCm)
	{
		UpdateNormals();
		if (LimitCm <= 0 || (!bSelfContact && Probes.IsEmpty()))
		{
			return;
		}

		TArray<FVector> Offsets;
		Offsets.Init(FVector::ZeroVector, Positions.Num());
		if (bSelfContact)
		{
			SolveSelfContact(Offsets, 2 * LimitCm);
		}
		for (const FFullBodyContact& Probe : Probes)
		{
			if (Probe.Radius <= 0)
			{
				continue;
			}
			const double LengthSq = Probe.HalfAxis.SizeSquared();
			for (int32 V = 0; V < Positions.Num(); ++V)
			{
				const FVector Relative = Positions[V] - Probe.Center;
				const double T = LengthSq > UE_SMALL_NUMBER ?
					FMath::Clamp(FVector::DotProduct(Relative, Probe.HalfAxis) / LengthSq, -1.0, 1.0) : 0;
				const FVector Radial = Relative - Probe.HalfAxis * T;
				const double Depth = Probe.Radius - Radial.Size();
				if (Depth > 0 && FMath::Square(Depth) > Offsets[V].SizeSquared())
				{
					Offsets[V] = Radial.GetSafeNormal(UE_SMALL_NUMBER, -Normals[V]) * Depth;
				}
			}
		}

		if (!Offsets.ContainsByPredicate([](const FVector& D) { return !D.IsZero(); })) return;
		// Diffuse along mesh edges only. Hardness reduces travel, toughness spreads the load.
		TArray<FVector> NeighborSum;
		TArray<int32> NeighborCount;
		NeighborSum.Init(FVector::ZeroVector, Positions.Num());
		NeighborCount.Init(0, Positions.Num());
		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 A = Indices[I + Corner], B = Indices[I + (Corner + 1) % 3];
				NeighborSum[A] += Offsets[B];
				NeighborSum[B] += Offsets[A];
				++NeighborCount[A];
				++NeighborCount[B];
			}
		}
		for (int32 V = 0; V < Positions.Num(); ++V)
		{
			const FColor Mat = Materials.IsEmpty() ? FColor(0, 0, 255) : Materials[V];
			const double Cap = FMath::Min(LimitCm, 5.0 * Mat.B / 255.0);
			const FVector Mean = NeighborSum[V] / FMath::Max(1, NeighborCount[V]);
			const FVector Offset = FMath::Lerp(Offsets[V], Mean, 0.5 * Mat.G / 255.0);
			Offsets[V] = (Offset * (1.0 - Mat.R / 255.0)).GetClampedToMaxSize(Cap);
		}
		// A textile is often exported as two oppositely wound sheets with copies
		// along UV borders. Share pressure only where both vertices remain coincident.
		for (FIntPoint Pair : Seams)
		{
			if (!Positions[Pair.X].Equals(Positions[Pair.Y],.002)) continue;
			const double A = Offsets[Pair.X].SizeSquared(), B = Offsets[Pair.Y].SizeSquared();
			if (A+B > 1.e-12) Offsets[Pair.X] = (Offsets[Pair.X]*A+Offsets[Pair.Y]*B)/(A+B);
		}
		for (FIntPoint Pair : Seams)
			if (Positions[Pair.X].Equals(Positions[Pair.Y],.002)) Offsets[Pair.Y] = Offsets[Pair.X];
		for (int32 V = 0; V < Positions.Num(); ++V) Positions[V] += Offsets[V];
		UpdateNormals();
	}
}
