#pragma once

#include "Kismet/GameplayStatics.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace AdventureSave
{
	// Validate the complete byte stream before UE deserializes strings, arrays or class names.
	inline bool Encode(USaveGame* Object, TArray<uint8>& Data)
	{
		if (!UGameplayStatics::SaveGameToMemory(Object,Data)) return false;
		const uint32 Checksum = FCrc::MemCrc32(Data.GetData(),Data.Num());
		Data.Append(reinterpret_cast<const uint8*>(&Checksum),sizeof(Checksum));
		return true;
	}

	template<class T>
	T* DecodeBytes(TArray<uint8> Data)
	{
		if (Data.Num() <= sizeof(uint32)) return nullptr;
		uint32 Checksum;
		FMemory::Memcpy(&Checksum,Data.GetData()+Data.Num()-sizeof(Checksum),sizeof(Checksum));
		Data.SetNum(Data.Num()-sizeof(Checksum),EAllowShrinking::No);
		if (Checksum != FCrc::MemCrc32(Data.GetData(),Data.Num())) return nullptr;
		// The slot determines its type. Loading by the class name embedded in a UE header
		// fails when an earlier build put the class in a now-removed game module.
		FMemoryReader Reader = UGameplayStatics::StripSaveGameHeader(Data);
		if (Reader.IsError()) return nullptr;
		auto* Object = NewObject<T>();
		FObjectAndNameAsStringProxyArchive Archive(Reader,true);
		Object->Serialize(Archive);
		return Archive.IsError() ? nullptr : Object;
	}

	template<class T>
	T* Decode(const FString& Name)
	{
		TArray<uint8> Data;
		if (!UGameplayStatics::DoesSaveGameExist(Name,0) || !UGameplayStatics::LoadDataFromSlot(Data,Name,0)) return nullptr;
		return DecodeBytes<T>(MoveTemp(Data));
	}

	inline bool SaveProfile(USaveGame* Object,const FString& Name)
	{
		TArray<uint8> Data;
		auto* System = IPlatformFeaturesModule::Get().GetSaveGameSystem();
		return System && Encode(Object,Data) && System->SaveGame(false,*Name,0,Data);
	}

}
