namespace DungeonRunners.Client;

public static class AndroidTouchRuntime
{
    public const string Activity = "com.termux.x11.GameRuntimeActivity";
    public static readonly ClientPackage Data = ReadDataPackage();

    private static ClientPackage ReadDataPackage()
    {
        using var input = typeof(AndroidTouchRuntime).Assembly.GetManifestResourceStream("android-runtime.json") ?? throw new InvalidDataException("The Android runtime package is missing.");
        return System.Text.Json.JsonSerializer.Deserialize<ClientPackage>(input, Catalog.Json) ?? throw new InvalidDataException("Invalid Android runtime package.");
    }

    public static async Task PrepareDataAsync(string files, string profile, Downloads downloads, IProgress<ProgressInfo>? progress, CancellationToken token, bool intel32 = false)
    {
        if (profile == "armeabi-v7a" || (profile == "x86" && intel32)) return;
        if (profile is not ("arm64-v8a" or "x86_64")) throw new IOException("Unsupported Android runtime profile.");
        token.ThrowIfCancellationRequested();
        var runtime = SafeFiles.Under(files, "game-runtime");
        var ready = SafeFiles.Under(runtime, "wow64-" + profile + "-ready");
        if (File.Exists(ready) && new FileInfo(ready).Length <= 128 && File.ReadAllText(ready).Trim() == Data.Sha256) return;
        await downloads.VerifiedFileAsync(Data, SafeFiles.Under(runtime, "downloads"), progress, token, AndroidUpdates.ValidateUrl);
    }

    public static string? Profile(int api, IEnumerable<string> abis, bool intel32 = false, int pageSize = AndroidProfiles.SmallPage) =>
        SelectProfile(api, abis, pageSize, intel32, null);

    private static readonly (int Flag, string Abi, string Directory)[] Packages = [
        (AndroidProfiles.X64, "x86_64", "dungeon-runtime/x86_64"),
        (AndroidProfiles.X86, "x86", "dungeon-runtime/x86"),
        (AndroidProfiles.Arm, "armeabi-v7a", "dungeon-runtime"),
        (AndroidProfiles.Arm64, "arm64-v8a", "dungeon-runtime/arm64-v8a")
    ];

    private static string? SelectProfile(int api, IEnumerable<string> abis, int pageSize, bool intel32, Func<string, bool>? installed)
    {
        if (api < AndroidProfiles.MinApi) return null;
        int mask = 0;
        foreach (var abi in abis)
            foreach (var package in Packages)
                if (package.Abi == abi) { mask |= package.Flag; break; }
        if (!intel32) mask &= ~AndroidProfiles.X86;
        if (installed is not null)
            foreach (var package in Packages)
                if ((mask & package.Flag) != 0 && !installed(package.Directory)) mask &= ~package.Flag;
        var selected = AndroidProfiles.Select(mask, pageSize);
        foreach (var package in Packages)
            if (package.Flag == selected) return package.Abi;
        return null;
    }

    // A device can advertise an ARM translation layer alongside its x86
    // ABIs. Only launch a profile if the installed APK ships its data.
    public static string? InstalledProfile(int api, IEnumerable<string> abis, int pageSize, Func<string, bool> installed)
    {
        ArgumentNullException.ThrowIfNull(installed);
        return SelectProfile(api, abis, pageSize, true, installed);
    }

    public static bool Supported(int api, IEnumerable<string> abis) => Profile(api, abis) is not null;

    public static bool RequirementsReady(string files, string game, string profile)
    {
        var folder = profile switch {
            "armeabi-v7a" => "rootfs",
            "arm64-v8a" or "x86_64" or "x86" => "rootfs-" + profile,
            _ => throw new ArgumentException("Unsupported runtime profile.", nameof(profile))
        };
        var prefix = Path.Combine(files, "game-runtime", folder, "root/.wine/drive_c/windows", profile is "armeabi-v7a" or "x86" ? "system32" : "syswow64");
        return new[] {
            ("d3dx9_31.dll", "e2065619fe6eb0034833b1dc0369deb4a6edc3110e38a1132eeafcf430c578a5"),
            ("d3dx9_40.dll", "16fd909aeb68d0d1aca8529dc7f78880b97d6649d70ce8d03a2c858bc28e216b")
        }.All(item => new[] { game, prefix }.Any(folder => {
            var path = Path.Combine(folder, item.Item1);
            try {
                using var input = File.OpenRead(path);
                return Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(input)).Equals(item.Item2, StringComparison.OrdinalIgnoreCase);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
        }));
    }
}
