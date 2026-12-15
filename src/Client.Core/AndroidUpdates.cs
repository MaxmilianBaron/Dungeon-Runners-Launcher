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
        return ReadRelease(document.RootElement);
    }

    private static ClientPackage ReadRelease(JsonElement release)
    {
        var tag = release.GetProperty("tag_name").GetString() ?? "";
        if (tag.Length is < 1 or > 64 || tag.Any(c => !char.IsAsciiLetterOrDigit(c) && c is not ('.' or '-' or '_'))
            || release.GetProperty("draft").GetBoolean()
            || release.GetProperty("prerelease").GetBoolean() && !tag.StartsWith("android-v", StringComparison.Ordinal)) throw new InvalidDataException("Invalid Android release channel.");
        return PublishedRelease.ReadAsset(release, AssetName, "https://github.com" + Prefix + tag + "/" + AssetName, MaximumApk,
            "The Android release is incomplete.", "The Android release has no valid checksum.");
    }

    public static ClientPackage? ReadFeed(byte[] metadata)
    {
        using var document = Open(metadata);
        var releases = document.RootElement;
        if (releases.ValueKind != JsonValueKind.Array || releases.GetArrayLength() > 20) throw new InvalidDataException("Invalid Android release list.");
        foreach (var release in releases.EnumerateArray().OrderBy(r => r.GetProperty("prerelease").GetBoolean()))
        {
            if (release.GetProperty("draft").GetBoolean()) continue;
            if (!release.GetProperty("assets").EnumerateArray().Any(a => a.GetProperty("name").GetString() == AssetName)) continue;
            return ReadRelease(release);
        }
        return null;
    }

    public static async Task<AndroidUpdate?> CheckAsync(string installedApk, Downloads downloads, CancellationToken token)
    {
        byte[] metadata;
        try { metadata = await downloads.ReadAsync(Api, 1024 * 1024, ValidateUrl, token); }
        catch (HttpRequestException error) when (error.StatusCode == System.Net.HttpStatusCode.NotFound) { return null; }
        var package = ReadFeed(metadata);
        if (package is null) return null;
        var available = new FileInfo(installedApk).Length != package.Size || await Catalog.HashAsync(installedApk, token) != package.Sha256;
        return new(package, available);
    }
}
