using System.ComponentModel;
using System.Text.Json;

namespace DungeonRunners.Client;

// A display snapshot only. File operations always recheck the installation and running game.
public sealed class InstallationStatus
{
    public bool GamePresent { get; private set; }
    public bool Installed { get; private set; }
    public bool Running { get; private set; }
    public bool HasLog { get; private set; }
    public bool HasRuntime { get; private set; }
    public bool RemovalPending { get; private set; }
    public IReadOnlyList<string> Addons { get; private set; } = Array.Empty<string>();
    public ClientManifest? Manifest { get; private set; }
    private byte[]? signedBytes;
    private string? verifiedKey;

    public bool SameDisplayAs(InstallationStatus? other) =>
        other is not null && GamePresent == other.GamePresent && Installed == other.Installed && Running == other.Running
        && HasLog == other.HasLog && HasRuntime == other.HasRuntime && RemovalPending == other.RemovalPending
        && ReferenceEquals(Manifest, other.Manifest) && Addons.SequenceEqual(other.Addons);

    public static InstallationStatus Read(string directory, string publicKey, Func<bool> gameRunning, InstallationStatus? previous = null)
    {
        var state = new InstallationStatus();
        try { state.Running = gameRunning(); }
        catch (Exception e) when (e is Win32Exception or InvalidOperationException or IOException or UnauthorizedAccessException)
        {
            state.Running = true;
        }

        try
        {
            var root = SafeFiles.Root(directory);
            state.GamePresent = File.Exists(SafeFiles.Under(root, "DungeonRunners.exe"));
            state.HasLog = GameSession.LatestLog(root) is not null;
            state.RemovalPending = AddonRemoval.Pending(root);
            state.Installed = GameLaunch.IsInstalled(root);
            (state.HasRuntime, state.Addons) = AddonCatalog.ReadStatus(root);

            var signed = Installer.ReadInstalledManifest(root);
            if (signed is not null)
            {
                // Compare exact contents, including the signature. Timestamps alone can miss replacements.
                state.Manifest = previous?.verifiedKey == publicKey && previous?.signedBytes is { } known && signed.AsSpan().SequenceEqual(known)
                    ? previous.Manifest : Catalog.Verify(signed, publicKey);
                state.signedBytes = signed;
                state.verifiedKey = publicKey;
            }
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or JsonException) { }
        return state;
    }
}
