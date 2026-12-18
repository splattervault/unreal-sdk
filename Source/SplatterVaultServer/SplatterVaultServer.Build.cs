// Copyright (c) SplatterVault. Licensed under the MIT License.

using UnrealBuildTool;

public class SplatterVaultServer : ModuleRules
{
	public SplatterVaultServer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"HTTP",
			"Json",
			"SplatterVault"
		});
		PrivateDependencyModuleNames.Add("Projects");

		bool bOlderEngine = Target.Version.MajorVersion == 5 && Target.Version.MinorVersion <= 5;
		if (bOlderEngine)
		{
			PCHUsage = PCHUsageMode.NoPCHs;
		}

		// The Editor target always builds this module, so it must not throw on 5.3/5.4. Below 5.5 it compiles empty
		// and any server header include fails with a clear #error.
		bool bSupported = Target.Version.MajorVersion > 5 || (Target.Version.MajorVersion == 5 && Target.Version.MinorVersion >= 5);
		PublicDefinitions.Add("SV_SERVER_ENGINE_SUPPORTED=" + (bSupported ? "1" : "0"));
	}
}
