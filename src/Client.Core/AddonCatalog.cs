using System.Collections.Frozen;
using System.Text.Json;

namespace DungeonRunners.Client;

public sealed record AddonDefinition(string Id, string Directory, string Name, string Description, string[] LegacyDirectories)
{
    public string Path => "Addons/" + Directory + "/addon.ini";
    public IEnumerable<string> Paths => new[] { Path }.Concat(LegacyDirectories.Select(d => "Addons/" + d + "/addon.ini"));
}

public static class AddonCatalog
{
    public const string SelectionPath = "Addons/Runtime/selection.json";
    private sealed record Selection(int Schema, string[] Addons, string[] Definitions);
    public static IReadOnlyList<AddonDefinition> All { get; } = Load();

    private static readonly FrozenDictionary<string, AddonDefinition> ById = All.ToFrozenDictionary(a => a.Id, StringComparer.Ordinal);
    private static readonly FrozenDictionary<string, string[]> PathsById = All.ToFrozenDictionary(a => a.Id, a => a.Paths.ToArray(), StringComparer.Ordinal);
    private static readonly FrozenSet<string> Definitions = PathsById.Values.SelectMany(paths => paths).ToFrozenSet(StringComparer.Ordinal);
    private static readonly FrozenSet<string> SavedDefinitions = Definitions.Select(SavedPath).ToFrozenSet(StringComparer.Ordinal);

    private static AddonDefinition[] Load()
    {
        using var stream = typeof(AddonCatalog).Assembly.GetManifestResourceStream("addon-catalog.json")!;
        return JsonSerializer.Deserialize<AddonDefinition[]>(stream, Catalog.Json)!;
    }

    public static AddonDefinition Find(string id) => id is not null && ById.TryGetValue(id, out var addon) ? addon : throw new InvalidDataException("Unknown addon.");
    public static bool HasSelection(string root) => File.Exists(SafeFiles.Under(root, SelectionPath));
    private static bool HasRuntime(string root) => File.Exists(SafeFiles.Under(root, "Addons/Runtime/Addons.dll"));
    private static bool HasDefinition(string root, IEnumerable<string> paths) => paths.Any(p => File.Exists(SafeFiles.Under(root, p)));
    public static bool Installed(string root, AddonDefinition addon) => HasRuntime(root) && HasDefinition(root, addon.Paths);
    public static string[] InstalledIds(string root) => HasRuntime(root) ? ScanDefinitions(root) : [];
    public static string[] ActiveIds(string root)
    {
        var selected = ReadSelection(root);
        return HasRuntime(root) ? selected ?? ScanDefinitions(root) : [];
    }

    // Display unreadable rows as absent. Operations that modify files always use the strict scan.
    public static (bool HasRuntime, string[] Ids) ReadStatus(string root) =>
        HasRuntime(root) ? (true, ScanDefinitions(root, forDisplay: true)) : (false, []);

    private static string[] ScanDefinitions(string root, bool forDisplay = false)
    {
        var ids = new List<string>(All.Count);
        foreach (var addon in All)
        {
            try { if (HasDefinition(root, PathsById[addon.Id])) ids.Add(addon.Id); }
            catch (Exception e) when (forDisplay && e is IOException or UnauthorizedAccessException or ArgumentException) { }
        }
        return ids.ToArray();
    }

    public static string[]? ReadSelection(string root)
    {
        var path = SafeFiles.Under(root, SelectionPath);
        if (!File.Exists(path))
        {
            if (Directory.Exists(path)) throw new InvalidDataException("Invalid addon selection target.");
            return null;
        }
        if (new FileInfo(path).Length is < 1 or > 8192) throw new InvalidDataException("Invalid addon selection size.");
        return ParseSelection(File.ReadAllBytes(path));
    }

    internal static string[] ParseSelection(byte[] bytes)
    {
        if (bytes.Length is < 1 or > 8192) throw new InvalidDataException("Invalid addon selection size.");
        var selection = JsonSerializer.Deserialize<Selection>(bytes, Catalog.Json) ?? throw new InvalidDataException("Invalid addon selection.");
        if (selection.Schema != 1 || selection.Addons is null || selection.Addons.Length > All.Count + 1 || selection.Addons.Distinct(StringComparer.Ordinal).Count() != selection.Addons.Length)
            throw new InvalidDataException("Invalid addon selection.");
        var selected = selection.Addons.Select(id => id == "sort-bank-pages" ? "loadouts" : Find(id).Id).Distinct(StringComparer.Ordinal).ToArray();
        var current = selected.SelectMany(id => PathsById[id]).Order(StringComparer.Ordinal);
        var previous = selection.Addons.SelectMany(id => id == "sort-bank-pages" ? new[] { "Addons/SortBankPages/addon.ini" } : id == "loadouts" ? new[] { "Addons/Loadouts/addon.ini" } : Find(id).Paths).Order(StringComparer.Ordinal);
        if (selection.Definitions is null || !(selection.Definitions.Order(StringComparer.Ordinal).SequenceEqual(current) || selection.Definitions.Order(StringComparer.Ordinal).SequenceEqual(previous)))
            throw new InvalidDataException("Invalid addon selection definitions.");
        return selected;
    }

    public static byte[] SelectionBytes(IEnumerable<string> ids)
    {
        var selected = ids.Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal).ToArray();
        foreach (var id in selected) Find(id);
        return JsonSerializer.SerializeToUtf8Bytes(new Selection(1, selected, selected.SelectMany(id => PathsById[id]).Order(StringComparer.Ordinal).ToArray()), Catalog.Json);
    }

    public static bool Includes(string path, IReadOnlyCollection<string>? ids) => ids is null || !path.EndsWith("/addon.ini", StringComparison.Ordinal) || ids.Any(id => PathsById.TryGetValue(id, out var paths) && paths.Contains(path, StringComparer.Ordinal));
    public static bool DefinitionPath(string path) => Definitions.Contains(path);
    public static string SavedPath(string path) => DefinitionPath(path) ? path[..^9] + "addon.saved.ini" : throw new InvalidDataException("Unknown addon definition.");
    public static bool SavedDefinitionPath(string path) => SavedDefinitions.Contains(path);
}
