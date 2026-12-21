// SPDX-License-Identifier: MIT
using UnrealBuildTool;
using System.IO;

public class SuperEasySteamPlugin : ModuleRules
{
    public SuperEasySteamPlugin(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        PrivateDependencyModuleNames.Add("Sockets");
        if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.Add("ws2_32.lib");

        PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "SuperEasySteamBootstrap" });
        // The Unreal session interface is used only for optional LAN/Null sessions,
        // never to initialize Steam or to provide online Steam features.
        PrivateDependencyModuleNames.AddRange(new string[] { "OnlineSubsystem", "OnlineSubsystemUtils" });

        bool bDesktopSteam = Target.Platform == UnrealTargetPlatform.Win64 ||
                             Target.Platform == UnrealTargetPlatform.Linux ||
                             Target.Platform == UnrealTargetPlatform.Mac;
        PublicDefinitions.Add("WITH_SUPEREASY_STEAM=" + (bDesktopSteam ? "1" : "0"));
        if (!bDesktopSteam) return;

        // Let this engine's own rules select the version. Never mix SDK providers.
        string EngineSteam = Path.Combine(EngineDirectory, "Source", "ThirdParty", "Steamworks");
        bool HasEngineSdk = File.Exists(Path.Combine(EngineSteam, "Steamworks.Build.cs"))
            && System.Linq.Enumerable.Any(Directory.EnumerateFiles(EngineSteam, "steam_api.h", SearchOption.AllDirectories));
        // The Windows loader in SuperEasySteamRuntime.cpp reads this switch. If you move
        // the staged DLL, update that loader as well as RuntimeDependencies below.
        PrivateDefinitions.Add("SES_ENGINE_STEAMWORKS=" + (HasEngineSdk ? "1" : "0"));
        if (HasEngineSdk)
        {
            System.Console.WriteLine("SES Steamworks SDK: Unreal Engine module " + EngineSteam);
            AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
            return;
        }

        // Optional fallback for an engine installation without Steamworks.
        string Sdk = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "ThirdParty", "Steamworks", "sdk"));
        string Header = Path.Combine(Sdk, "public", "steam", "steam_api.h");
        string Library = "";
        string Runtime = "";
        string RuntimeName = "";
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            Library = Path.Combine(Sdk, "redistributable_bin", "win64", "steam_api64.lib");
            Runtime = Path.Combine(Sdk, "redistributable_bin", "win64", "steam_api64.dll");
            RuntimeName = "steam_api64.dll";
        }
        else if (Target.Platform == UnrealTargetPlatform.Linux)
        {
            Library = Path.Combine(Sdk, "redistributable_bin", "linux64", "libsteam_api.so");
            Runtime = Library;
            RuntimeName = "libsteam_api.so";
        }
        else if (Target.Platform == UnrealTargetPlatform.Mac)
        {
            Library = Path.Combine(Sdk, "redistributable_bin", "osx", "libsteam_api.dylib");
            Runtime = Library;
            RuntimeName = "libsteam_api.dylib";
        }
        if (File.Exists(Header) && File.Exists(Library) && File.Exists(Runtime))
        {
            System.Console.WriteLine("SES Steamworks SDK: plugin fallback " + Sdk);
            PublicIncludePaths.Add(Path.Combine(Sdk, "public"));
            PublicAdditionalLibraries.Add(Library);
            if (Target.Platform == UnrealTargetPlatform.Win64)
                // The runtime resolves the DLL explicitly before its first Steam call. This lets
                // a missing file produce a startup diagnostic instead of a module load failure.
                PublicDelayLoadDLLs.Add(RuntimeName);
            string Destination = Target.Platform == UnrealTargetPlatform.Win64
                ? "$(TargetOutputDir)/SESFallback/" : "$(TargetOutputDir)/";
            RuntimeDependencies.Add(Destination + RuntimeName, Runtime);
        }
        else
        {
            throw new BuildException("Super Easy Steam requires the Unreal Steamworks module and SDK headers in "
                + EngineSteam + " or a complete fallback SDK in " + Sdk);
        }
    }
}
