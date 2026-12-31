// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

public class SenkaBanrenTarget : TargetRules
{
	public SenkaBanrenTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("SenkaBanren");

		// Only trim the Win64 game. Keep the editor's tools and import pipeline intact.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			DisablePlugins.AddRange(new[]
			{
				"AllToolsets", "ModelContextProtocol",
				"PCG", "MsQuic", "TcpMessaging",
				"LauncherChunkInstaller", "ChunkDownloader",
				"NNEDenoiser", "NFORDenoise",
				"MediaPlate", "MediaCompositing", "ImgMedia",
				"WebMMoviePlayer", "WindowsMoviePlayer", "WmfMedia",
				"Bridge", "Fab", "MetaHumanSDK", "GLTFExporter",
				"Interchange", "InterchangeAssets", "InterchangeAxfAssets"
			});
		}
	}
}
