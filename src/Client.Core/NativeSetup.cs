using System.Diagnostics;
using System.Text.Json;

namespace DungeonRunners.Client;

internal static class NativeSetup
{
    internal static bool Available => !OperatingSystem.IsAndroid() &&
        typeof(NativeSetup).Assembly.GetManifestResourceInfo("addon-setup") != null;

    internal static async Task<byte[]> PrepareAsync(string root, byte[] manifest, byte[] archive, byte[] metadata, CancellationToken token)
    {
        var temp = Directory.CreateTempSubdirectory("addon-setup-");
        try
        {
            var exe = Path.Combine(temp.FullName, OperatingSystem.IsWindows() ? "addon-setup.exe" : "addon-setup");
            using (var source = typeof(NativeSetup).Assembly.GetManifestResourceStream("addon-setup")!)
            await using (var dest = new FileStream(exe, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                await source.CopyToAsync(dest, token);
            if (!OperatingSystem.IsWindows())
                File.SetUnixFileMode(exe, UnixFileMode.UserRead | UnixFileMode.UserExecute);
            var package = Path.Combine(temp.FullName, "package.json");
            var zip = Path.Combine(temp.FullName, "addons.zip");
            var output = Path.Combine(temp.FullName, "ui.bin");
            await File.WriteAllBytesAsync(package, manifest, token);
            await File.WriteAllBytesAsync(zip, archive, token);
            var command = new ProcessStartInfo(exe) {
                WorkingDirectory = temp.FullName, UseShellExecute = false, CreateNoWindow = true,
                ArgumentList = { "prepare", root, package, zip, output }
            };
            using var child = Process.Start(command) ?? throw new IOException("Cannot run addon setup.");
            await child.WaitForExitAsync(CancellationToken.None);
            token.ThrowIfCancellationRequested();
            if (child.ExitCode != 0) throw new InvalidDataException("Addon setup rejected the package or game data.");
            using var info = JsonDocument.Parse(metadata);
            var size = new FileInfo(output).Length;
            if (size is < 1 or > 33554432 || size != info.RootElement.GetProperty("size").GetInt64())
                throw new InvalidDataException("Invalid addon resource size.");
            var bytes = await File.ReadAllBytesAsync(output, token);
            if (Catalog.Hash(bytes) != info.RootElement.GetProperty("sha256").GetString())
                throw new InvalidDataException("Invalid addon resource digest.");
            return bytes;
        }
        finally { temp.Delete(true); }
    }
}
