using System.Text.Json;

namespace DungeonRunners.Client;

// Stored names are shared with journals written by previous versions.
internal sealed record FileChange(string Path, string? Before, string? After);

internal sealed record FileJournal(string Id, bool Committed, FileChange[] Files)
{
    internal static FileJournal Create(FileChange[] files) => new(Guid.NewGuid().ToString("N"), false, files);

    internal void Save(string root, string relative) =>
        SafeFiles.WriteAtomic(SafeFiles.Under(root, relative), JsonSerializer.SerializeToUtf8Bytes(this, Catalog.Json));

    internal bool IsValid(int limit, Func<FileChange, bool> allowed)
    {
        if (Id is not { Length: 32 } || !Id.All(Uri.IsHexDigit) || Files is null || Files.Length == 0 || Files.Length > limit)
            return false;
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        return Files.All(e => e is not null && e.Path is not null && seen.Add(e.Path)
            && (e.Before is not null || e.After is not null)
            && (e.Before is null || Catalog.IsHash(e.Before)) && (e.After is null || Catalog.IsHash(e.After)) && allowed(e));
    }

    internal bool Finish(string path, string backup, Func<string, byte[]> readBackup,
        Func<string, string?> currentHash, Action<string, byte[]?> restore)
    {
        if (!Committed)
        {
            void Check(FileChange change)
            {
                var current = currentHash(change.Path);
                if (current != change.Before && current != change.After)
                    throw new IOException("A file changed during recovery. The file and backup were preserved.");
            }

            // Verify every original before touching the first target. Recheck each target immediately before writing.
            var originals = new Dictionary<string, byte[]>(StringComparer.Ordinal);
            foreach (var change in Files)
            {
                if (change.Before is not null)
                {
                    var bytes = readBackup(SafeFiles.Under(backup, change.Path));
                    if (Catalog.Hash(bytes) != change.Before) throw new IOException("The recovery backup is damaged.");
                    originals.Add(change.Path, bytes);
                }
                Check(change);
            }
            for (var i = Files.Length - 1; i >= 0; --i)
            {
                var change = Files[i];
                Check(change);
                restore(change.Path, change.Before is null ? null : originals[change.Path]);
            }
        }
        Directory.CreateDirectory(backup);
        File.Move(path, SafeFiles.Under(backup, Committed ? "installed.json" : "restored.json"));
        return true;
    }
}
