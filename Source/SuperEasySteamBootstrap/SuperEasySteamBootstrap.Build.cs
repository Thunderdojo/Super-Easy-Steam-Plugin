// SPDX-License-Identifier: MIT
using UnrealBuildTool;
using System.IO;

public class SuperEasySteamBootstrap : ModuleRules
{
    public SuperEasySteamBootstrap(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        PublicDependencyModuleNames.Add("Core");
        bool bSupported = Target.Platform == UnrealTargetPlatform.Win64;
        PrivateDefinitions.Add("WITH_SES_BOOTSTRAP=" + (bSupported ? "1" : "0"));
        if (!bSupported) return;

        // Mirror the feature module's Steamworks provider. Only the feature
        // module stages the fallback DLL. Both modules use the same process DLL.
        string EngineSteam = Path.Combine(EngineDirectory, "Source", "ThirdParty", "Steamworks");
        bool HasEngineSdk = File.Exists(Path.Combine(EngineSteam, "Steamworks.Build.cs"))
            && System.Linq.Enumerable.Any(Directory.EnumerateFiles(EngineSteam, "steam_api.h", SearchOption.AllDirectories));
        PrivateDefinitions.Add("SES_ENGINE_STEAMWORKS=" + (HasEngineSdk ? "1" : "0"));
        if (HasEngineSdk)
        {
            AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
            return;
        }
        string Sdk = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "ThirdParty", "Steamworks", "sdk"));
        PublicIncludePaths.Add(Path.Combine(Sdk, "public"));
        PublicAdditionalLibraries.Add(Path.Combine(Sdk, "redistributable_bin", "win64", "steam_api64.lib"));
        PublicDelayLoadDLLs.Add("steam_api64.dll");
    }
}
