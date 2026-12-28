namespace DungeonRunners.Client;

internal static class DisplaySettings
{
    internal static bool Apply(string root, Func<byte[]?, byte[]> profile, string backupPrefix,
        Func<bool> canWrite, CancellationToken token, Action? committing = null)
    {
        var path = SafeFiles.Under(root, "config/User.cfg");
        byte[]? Read()
        {
            if (!File.Exists(path)) return null;
            if (new FileInfo(path).Length > 1024 * 1024) throw new IOException("Game display settings are too large.");
            return File.ReadAllBytes(path);
        }

        var previous = Read();
        var applied = profile(previous);
        if (previous is not null && previous.AsSpan().SequenceEqual(applied)) return false;
        token.ThrowIfCancellationRequested();
        if (!canWrite()) return false;
        if (previous is not null)
        {
            var backup = SafeFiles.Under(root, $".dr-client/backups/{backupPrefix}-{Guid.NewGuid():N}.cfg");
            SafeFiles.WriteAtomic(backup, previous);
            if (!File.ReadAllBytes(backup).AsSpan().SequenceEqual(previous))
                throw new IOException("The game display settings could not be backed up.");
        }
        SafeFiles.NoLinks(path);
        var current = Read();
        if ((previous is null) != (current is null) || !previous.AsSpan().SequenceEqual(current))
            throw new IOException("Game display settings changed. Select Play to retry.");
        token.ThrowIfCancellationRequested();
        committing?.Invoke();
        SafeFiles.WriteAtomic(path, applied);
        return true;
    }
}
