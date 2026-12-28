using System.Text.Json;

namespace DungeonRunners.Client;

public sealed record AndroidUpdate(ClientPackage Package, bool Available);

public static class AndroidUpdates
{
    public const string Api = "https://api.github.com/repos/MaxmilianBaron/Dungeon-Runners-Launcher/releases?per_page=20";
    public const string AssetName = "DungeonRunners-Android.apk";
    public const int MaximumApk = 512 * 1024 * 1024;
    private const string Prefix = "/MaxmilianBaron/Dungeon-Runners-Launcher/releases/download/";

    public static Uri ValidateUrl(string value) => PublishedRelease.ValidateDownload(value, Api, Prefix, "Android update");

    private static JsonDocument Open(byte[] metadata)
    {
        if (metadata.Length > 1024 * 1024) throw new InvalidDataException("Android release response is too large.");
        return JsonDocument.Parse(metadata);
    }

    public static ClientPackage Read(byte[] metadata)
    {
        using var document = Open(metadata);
        return ReadRelease(document.RootElement, AssetName);
    }

    private static ClientPackage ReadRelease(JsonElement release, string assetName)
    {
        var tag = release.GetProperty("tag_name").GetString() ?? "";
        if (tag.Length is < 1 or > 64 || tag.Any(c => !char.IsAsciiLetterOrDigit(c) && c is not ('.' or '-' or '_'))
            || release.GetProperty("draft").GetBoolean()
            || release.GetProperty("prerelease").GetBoolean() && !tag.StartsWith("android-v", StringComparison.Ordinal)) throw new InvalidDataException("Invalid Android release channel.");
        return PublishedRelease.ReadAsset(release, assetName, "https://github.com" + Prefix + tag + "/" + assetName, MaximumApk,
            "The Android release is incomplete.", "The Android release has no valid checksum.");
    }

    // Keep an installer for both bitnesses of the selected family. A 64-bit
    // process can still need the companion 32-bit game runtime.
    private static string? FamilyAsset(string? profile) => profile switch
    {
        "armeabi-v7a" or "arm64-v8a" => "DungeonRunners-Android-arm.apk",
        "x86" or "x86_64" => "DungeonRunners-Android-x86.apk",
        _ => null
    };

    public static ClientPackage? ReadFeed(byte[] metadata, string? profile = null) =>
        SelectRelease(metadata, profile).Selected;

    private static (ClientPackage? Selected, ClientPackage? Full) SelectRelease(byte[] metadata, string? profile)
    {
        using var document = Open(metadata);
        var releases = document.RootElement;
        if (releases.ValueKind != JsonValueKind.Array || releases.GetArrayLength() > 20) throw new InvalidDataException("Invalid Android release list.");
        foreach (var release in releases.EnumerateArray().OrderBy(r => r.GetProperty("prerelease").GetBoolean()))
        {
            if (release.GetProperty("draft").GetBoolean()) continue;
            bool Contains(string name) => release.GetProperty("assets").EnumerateArray()
                .Any(asset => asset.GetProperty("name").GetString() == name);
            // An optional download must never outrank the current full release.
            if (!Contains(AssetName)) continue;
            var full = ReadRelease(release, AssetName);
            if (FamilyAsset(profile) is { } family && Contains(family))
                return (ReadRelease(release, family), full);
            return (full, null);
        }
        return (null, null);
    }

    public static async Task<AndroidUpdate?> CheckAsync(string installedApk, Downloads downloads, CancellationToken token, string? profile = null)
    {
        byte[] metadata;
        try { metadata = await downloads.ReadAsync(Api, 1024 * 1024, ValidateUrl, token); }
        catch (HttpRequestException error) when (error.StatusCode == System.Net.HttpStatusCode.NotFound) { return null; }
        var (package, full) = SelectRelease(metadata, profile);
        if (package is null) return null;
        long size = new FileInfo(installedApk).Length;
        if (size != package.Size && size != full?.Size) return new(package, true);
        string digest = await Catalog.HashAsync(installedApk, token);
        if (full is not null && size == full.Size && digest == full.Sha256) return new(full, false);
        return new(package, size != package.Size || digest != package.Sha256);
    }
}
