using System.Text.Json;
using DungeonRunners.Client;

internal static class LauncherChecks
{
    internal static void Run(string root, string scratch, string publicKey)
    {
        CheckStatus(root, publicKey);
        CheckFeeds();
        CheckRecovery(SafeFiles.Under(scratch, "graphics"), true);
        CheckRecovery(SafeFiles.Under(scratch, "addons"), false);
        Console.WriteLine("PASS installation snapshots, addon selection, release feeds and file recovery.");
    }

    private static void Require(bool ok, string detail)
    {
        if (!ok) throw new InvalidOperationException(detail);
    }

    private static void CheckStatus(string root, string key)
    {
        InstallationStatus Scan(InstallationStatus? previous = null) =>
            InstallationStatus.Read(root, key, () => false, previous);

        var first = Scan();
        Require(first.Installed && first.Manifest is not null && Scan(first).SameDisplayAs(first), "Unstable snapshot.");
        var file = SafeFiles.Under(root, ".dr-client/manifest.json");
        var saved = File.ReadAllBytes(file);
        var time = File.GetLastWriteTimeUtc(file);
        var edited = saved.ToArray();
        edited[0] = 0;
        SafeFiles.WriteAtomic(file, edited);
        File.SetLastWriteTimeUtc(file, time);
        Require(Scan(first).Manifest is null, "Reused changed manifest with matching length and time.");
        SafeFiles.WriteAtomic(file, saved);

        var addon = AddonCatalog.All.FirstOrDefault(a => a.LegacyDirectories.Length != 0) ?? AddonCatalog.All.First();
        var runtime = SafeFiles.Under(root, "Addons/Runtime/Addons.dll");
        SafeFiles.WriteAtomic(SafeFiles.Under(root, addon.Paths.Last()), [1]);
        Require(Scan(first).Addons.Count == 0, "Counted a definition without a runtime.");
        SafeFiles.WriteAtomic(runtime, [1]);
        var next = Scan(first);
        Require(next.Addons.SequenceEqual([addon.Id]) && !next.SameDisplayAs(first), "Missed externally installed addon.");
        SafeFiles.WriteAtomic(SafeFiles.Under(root, AddonCatalog.SelectionPath), AddonCatalog.SelectionBytes([]));
        Require(AddonCatalog.ActiveIds(root).Length == 0 && Scan(next).Addons.Count == 1, "Confused selection with installation.");
        File.Delete(runtime);
        Require(!Scan(next).HasRuntime && Scan(next).Addons.Count == 0, "Stale addon runtime.");
    }

    private static void CheckFeeds()
    {
        const string tag = "V1.2.3";
        const string launcher = "Dungeon-Runners-Launcher";
        const string addons = "Dungeon-Runners-Addons";
        const string addonName = "Dungeon-Runners-Addons.zip";
        var hash = new string('a', 64);
        object Release(string repo, string name, int count = 1, int size = 1, bool preview = false, string version = tag) =>
            new { tag_name = version, draft = false, prerelease = preview, assets = Enumerable.Repeat(new {
                name, size, digest = "sha256:" + hash,
                browser_download_url = $"https://github.com/MaxmilianBaron/{repo}/releases/download/{version}/{name}"
            }, count) };
        static byte[] Json(object obj) => JsonSerializer.SerializeToUtf8Bytes(obj);
        static void Reject(Action read)
        {
            try { read(); }
            catch (InvalidDataException) { return; }
            throw new InvalidOperationException("Accepted an invalid release asset.");
        }
        var desktop = LauncherUpdates.AssetName("linux-x64");
        Require(!LauncherUpdates.ReadRelease(Json(Release(launcher, desktop)), "linux-x64", hash).Available, "Current desktop release.");
        Require(AddonBridge.ReadAsset(Json(Release(addons, addonName)), addonName).Sha256 == hash, "Invalid addon identity.");
        var mobile = AndroidUpdates.AssetName;
        var beta = Release(launcher, mobile, preview: true, version: "android-v1.2.4");
        Require(AndroidUpdates.ReadFeed(Json(new[] { beta }))?.Sha256 == hash, "Missing Android channel.");
        Require(AndroidUpdates.ReadFeed(Json(new[] { beta, Release(launcher, mobile) }))!.Url.Contains("/" + tag + "/"), "Stable release lost priority.");
        Reject(() => AndroidUpdates.ReadFeed(Json(new[] { Release(launcher, mobile, count: 2) })));
        Reject(() => AndroidUpdates.Read(Json(Release(launcher, mobile, size: AndroidUpdates.MaximumApk + 1))));
        Reject(() => LauncherUpdates.ReadRelease(Json(Release(launcher, desktop, preview: true)), "linux-x64", hash));
        Reject(() => LauncherUpdates.ReadRelease(Json(Release(addons, desktop)), "linux-x64", hash));
        Reject(() => AddonBridge.ReadAsset(Json(Release(addons, addonName, size: 32 * 1024 * 1024 + 1)), addonName));
        Reject(() => AddonBridge.ReadAsset(Json(Release(launcher, addonName)), addonName));
        Reject(() => AddonBridge.ReadAsset(Json(Release(addons, addonName, version: "v1.2.3")), addonName));
    }

    private static void CheckRecovery(string root, bool graphics)
    {
        var id = Guid.NewGuid().ToString("N");
        string PathOf(string name) => SafeFiles.Under(root, name);
        bool Recover() => graphics ? GraphicsBackend.Recover(root) : AndroidAddons.Recover(root);
        var journal = PathOf(graphics ? ".dr-client/graphics-transaction.json" : ".dr-client/android-addon-install.json");
        var backup = (graphics ? ".dr-client/graphics-backups/" : ".dr-client/android-addon-backups/") + id + "/";
        var name = graphics ? "dgVoodoo.conf" : "Addons/Update.sh";
        var created = graphics ? ".dr-client/graphics.json" : "Addons/Runtime/ui.bin";
        var old = "original"u8.ToArray();
        var changed = "changed"u8.ToArray();
        object Entry(string path, string? before) => new { path, before, after = Catalog.Hash(changed) };
        var files = new[] { Entry(name, Catalog.Hash(old)), Entry(created, null) };
        SafeFiles.WriteAtomic(journal, JsonSerializer.SerializeToUtf8Bytes(new { id, committed = false, files }));
        SafeFiles.WriteAtomic(PathOf(backup + name), old);
        SafeFiles.WriteAtomic(PathOf(name), "user edit"u8.ToArray());
        SafeFiles.WriteAtomic(PathOf(created), changed);
        try { Recover(); throw new InvalidOperationException("Recovery discarded an edit."); }
        catch (IOException) { }
        Require(File.Exists(journal) && File.Exists(PathOf(created)) && File.ReadAllText(PathOf(name)) == "user edit",
            "Recovery modified files before checking every target.");
        SafeFiles.WriteAtomic(PathOf(name), changed);
        Require(Recover() && !Recover() && File.ReadAllBytes(PathOf(name)).SequenceEqual(old)
            && !File.Exists(PathOf(created)) && File.Exists(PathOf(backup + "restored.json")), "Incomplete rollback.");
        if (!graphics && !OperatingSystem.IsWindows())
            Require(File.GetUnixFileMode(PathOf(name)).HasFlag(UnixFileMode.UserExecute), "Lost script permissions.");
    }
}
