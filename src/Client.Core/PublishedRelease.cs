using System.Text.Json;

namespace DungeonRunners.Client;

internal static class PublishedRelease
{
    public static Uri Https(string value, string error)
    {
        if (!Uri.TryCreate(value, UriKind.Absolute, out var uri) || uri.Scheme != "https" ||
            !uri.IsDefaultPort || uri.UserInfo.Length != 0 || uri.Fragment.Length != 0)
            throw new InvalidDataException(error);
        return uri;
    }

    public static bool IsAssetHost(Uri uri) => uri.Host is "release-assets.githubusercontent.com" or "objects.githubusercontent.com";

    public static Uri ValidateDownload(string value, string api, string pathPrefix, string description)
    {
        var uri = Https(value, $"Invalid {description} address.");
        if (value == api || uri.Host == "github.com" && uri.AbsolutePath.StartsWith(pathPrefix, StringComparison.Ordinal)
            || IsAssetHost(uri)) return uri;
        throw new InvalidDataException($"Untrusted {description} address.");
    }

    public static ClientPackage ReadAsset(JsonElement release, string name, string expectedUrl, int limit,
        string missing, string invalid)
    {
        JsonElement asset = default;
        foreach (var candidate in release.GetProperty("assets").EnumerateArray())
        {
            if (candidate.GetProperty("name").GetString() != name) continue;
            if (asset.ValueKind != JsonValueKind.Undefined) throw new InvalidDataException(missing);
            asset = candidate;
        }
        if (asset.ValueKind == JsonValueKind.Undefined) throw new InvalidDataException(missing);
        var url = asset.GetProperty("browser_download_url").GetString();
        var digest = asset.GetProperty("digest").GetString() ?? "";
        var size = asset.GetProperty("size").GetInt64();
        if (url != expectedUrl || size <= 0 || size > limit || !digest.StartsWith("sha256:", StringComparison.Ordinal)
            || !Catalog.IsHash(digest[7..])) throw new InvalidDataException(invalid);
        return new(name, expectedUrl, size, digest[7..], Array.Empty<ClientFile>());
    }

    public static async Task<(byte[] Bytes, string Tag, string BaseUrl)> ReadAsync(
        string repositoryUrl, string asset, int limit, Downloads downloads, CancellationToken token)
    {
        var latest = repositoryUrl + "/releases/latest/download/" + asset;
        var prefix = repositoryUrl + "/releases/download/";
        string? tag = null, versioned = null;

        Uri Validate(string value)
        {
            if (tag is null && value == latest) return new Uri(latest);
            var uri = Https(value, "Invalid release download address.");
            if (tag is null)
            {
                if (!value.StartsWith(prefix, StringComparison.Ordinal) || uri.Query.Length != 0)
                    throw new InvalidDataException("The download did not resolve to a versioned release.");
                var segments = value[prefix.Length..].Split('/');
                if (segments.Length != 2 || segments[1] != asset || !IsVersionTag(segments[0]))
                    throw new InvalidDataException("Invalid versioned release asset.");
                tag = segments[0];
                versioned = prefix + tag + "/";
            }
            if (value != versioned + asset && !IsAssetHost(uri))
                throw new InvalidDataException("The download changed its release address.");
            return uri;
        }

        var bytes = await downloads.ReadAsync(latest, limit, Validate, token);
        if (tag is null || versioned is null)
            throw new InvalidDataException("The download has no verified release tag.");
        return (bytes, tag, versioned);
    }

    private static bool IsVersionTag(string value)
    {
        if (value.Length is 0 or >= 64) return false;
        var version = value[0] is 'v' or 'V' ? value[1..] : value;
        return version.All(c => char.IsAsciiDigit(c) || c == '.') && Version.TryParse(version, out _);
    }
}
