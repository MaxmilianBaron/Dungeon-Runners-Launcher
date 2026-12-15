using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using DungeonRunners.Client;

if (args.Length != 1) throw new ArgumentException("Provide a temporary parent directory.");
var parent = SafeFiles.Root(args[0]);
var scratch = SafeFiles.Under(parent, "recovery-check-" + Guid.NewGuid().ToString("N"));
var root = SafeFiles.Under(scratch, "game");
Directory.CreateDirectory(scratch);
using var key = ECDsa.Create(ECCurve.NamedCurves.nistP256);
var publicKey = key.ExportSubjectPublicKeyInfoPem();
const string statePath = ".dr-client/manifest.json";
const string dataPath = "game.pkg";
try
{
    await VerifyResume(scratch);
    var before = await Release("1.0.0", "first data");
    var after = await Release("1.0.1", "replacement data");
    var installer = new Installer(publicKey, CheckRoot);
    await Apply(installer, before);

    var reachedCommit = false;
    var interrupted = new Installer(publicKey, CheckRoot, point =>
    {
        if (point != "commit") return;
        reachedCommit = true;
        Check(Read(statePath).SequenceEqual(after.Manifest), "The new manifest did not participate in the file transaction.");
        Check(Read(dataPath).SequenceEqual(after.Data), "The new game data was not ready at commit.");
        throw new InterruptedCommit();
    });
    try { await Apply(interrupted, after); }
    catch (InterruptedCommit) { }
    Check(reachedCommit && Read(statePath).SequenceEqual(before.Manifest) && Read(dataPath).SequenceEqual(before.Data),
        "Rollback left mismatched game data and installed manifest.");

    var transaction = SafeFiles.Under(root, ".dr-client/transaction");
    foreach (var (path, oldBytes, newBytes) in new[]
    {
        (dataPath, before.Data, after.Data), (statePath, before.Manifest, after.Manifest)
    })
    {
        SafeFiles.WriteAtomic(SafeFiles.Under(transaction, "previous/" + path), oldBytes);
        SafeFiles.WriteAtomic(SafeFiles.Under(root, path), newBytes);
    }
    var files = new[]
    {
        new TransactionFile(dataPath, true, Hash(before.Data), Hash(after.Data)),
        new TransactionFile(statePath, true, Hash(before.Manifest), Hash(after.Manifest))
    };
    SafeFiles.WriteAtomic(SafeFiles.Under(transaction, "journal.json"), JsonSerializer.SerializeToUtf8Bytes(new Transaction(false, files), Catalog.Json));
    var launched = false;
    await installer.PreparePlayAsync(root, _ => throw new InvalidOperationException("Recovery requested the network."), default, _ => launched = true);
    Check(launched && Read(statePath).SequenceEqual(before.Manifest) && Read(dataPath).SequenceEqual(before.Data),
        "Play used the manifest from before recovery.");

    var changed = await Apply(installer, after);
    Check(changed.ChangedFiles == 1 && installer.InstalledManifest(root)?.Version == "1.0.1", "Update reported unexpected changed files or version.");
    var damaged = after.Data.ToArray();
    damaged[0] ^= 1;
    SafeFiles.WriteAtomic(SafeFiles.Under(root, dataPath), damaged);
    launched = false;
    try { await installer.PreparePlayAsync(root, after.Manifest, default, _ => launched = true); }
    catch (IOException error) when (error.Message.Contains("Select Repair", StringComparison.Ordinal)) { }
    Check(!launched, "Play accepted same-length damaged game data.");
    await Apply(installer, after);
    Check(Read(dataPath).SequenceEqual(after.Data), "Repair did not restore verified bytes.");
    LauncherChecks.Run(root, scratch, publicKey);
    await CheckLauncherReplacement();
    Console.WriteLine("PASS manifest rollback, offline recovery, corruption detection, Repair and interrupted launcher replacement.");
}
finally { SafeFiles.DeleteOwnedTree(parent, scratch); }

void CheckRoot(string path) => Check(path == root, "Unexpected test installation path.");
byte[] Read(string path) => File.ReadAllBytes(SafeFiles.Under(root, path));
static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
static void Check(bool success, string message) { if (!success) throw new IOException(message); }

Task<InstallResult> Apply(Installer installer, ReleaseFixture release) =>
    installer.ApplyAsync(root, release.Manifest, (_, _, _, _) => Task.FromResult(release.Archive), null, default);

async Task<ReleaseFixture> Release(string version, string text)
{
    var data = Encoding.ASCII.GetBytes(text);
    var archive = SafeFiles.Under(scratch, "package-" + version + ".zip");
    var files = new List<ClientFile>();
    using (var zip = ZipFile.Open(archive, ZipArchiveMode.Create))
    {
        foreach (var name in Catalog.Managed.Order(StringComparer.Ordinal))
        {
            var bytes = name == dataPath ? data : Encoding.ASCII.GetBytes("fixture " + name);
            using var entry = zip.CreateEntry(name).Open();
            await entry.WriteAsync(bytes);
            files.Add(new(name, bytes.Length, Hash(bytes), Catalog.Seeds.Contains(name)));
        }
    }
    var package = new ClientPackage("Game-Client.zip",
        "https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/download/v" + version + "/Game-Client.zip",
        new FileInfo(archive).Length, await Catalog.HashAsync(archive), files.ToArray());
    return new(archive, Catalog.Sign(new(2, version, [package]), key), data);
}

async Task CheckLauncherReplacement()
{
    var before = Encoding.ASCII.GetBytes("previous launcher");
    var after = Encoding.ASCII.GetBytes("next launcher");
    var directory = "launcher-update-" + Guid.NewGuid().ToString("N");
    var plan = new LauncherReplacementPlan(root, directory, Hash(before), Hash(after), 1, 1);
    var stage = SafeFiles.Under(root, ".dr-client/" + directory);
    var target = SafeFiles.Under(root, LauncherReplacement.ExecutableName);
    var marker = SafeFiles.Under(root, ".dr-client/launcher.sha256");
    var pending = SafeFiles.Under(root, ".dr-client/launcher-replacement.json");
    SafeFiles.WriteAtomic(SafeFiles.Under(stage, "previous"), before);
    SafeFiles.WriteAtomic(target, after, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);
    if (!OperatingSystem.IsWindows()) Check(File.GetUnixFileMode(target).HasFlag(UnixFileMode.UserExecute), "Unix replacement lost its executable bit.");
    SafeFiles.WriteAtomic(marker, Encoding.ASCII.GetBytes(plan.PreviousHash));
    var journal = JsonSerializer.SerializeToUtf8Bytes(plan, Catalog.Json);
    SafeFiles.WriteAtomic(pending, journal);
    await LauncherReplacement.RecoverAsync(root);
    Check(File.ReadAllText(marker) == plan.NewHash && !File.Exists(pending) && LauncherReplacement.ReadResult(root)?.Success == true,
        "Launcher recovery did not complete the matching update.");

    SafeFiles.WriteAtomic(target, before);
    SafeFiles.WriteAtomic(pending, journal);
    await LauncherReplacement.RecoverAsync(root);
    Check(File.ReadAllText(marker) == plan.PreviousHash && !File.Exists(pending) && LauncherReplacement.ReadResult(root)?.Success == false,
        "Launcher recovery did not preserve the rolled-back version.");

    var edited = Encoding.ASCII.GetBytes("another launcher");
    SafeFiles.WriteAtomic(target, edited);
    SafeFiles.WriteAtomic(pending, journal);
    var rejected = false;
    try { await LauncherReplacement.RecoverAsync(root); }
    catch (IOException error) when (error.Message.Contains("backup was preserved", StringComparison.Ordinal)) { rejected = true; }
    Check(rejected && File.Exists(pending) && File.ReadAllBytes(target).SequenceEqual(edited), "Recovery replaced an unknown launcher.");
}

static async Task VerifyResume(string directory)
{
    byte[] data = [1, 2, 3, 4, 5];
    var package = new ClientPackage("test.zip", "https://example.invalid/file", data.Length,
        Convert.ToHexStringLower(SHA256.HashData(data)), []);
    var cache = SafeFiles.Under(directory, "download");
    var partial = SafeFiles.Under(cache, package.Sha256 + ".part");
    var handler = new ResumeHandler(data, partial);
    using var downloads = new Downloads(handler);
    Task<string> Download() => downloads.VerifiedFileAsync(package, cache, null, default, url => new Uri(url));
    var result = await Download();
    Check(handler.Calls == 3 && File.ReadAllBytes(result).SequenceEqual(data) && !File.Exists(partial),
        "The interrupted download did not recover automatically after a rejected range.");
    Check(await Download() == result && handler.Calls == 3, "The verified package was downloaded twice.");

    var stalled = new StallHandler(data);
    using var interrupted = new Downloads(stalled);
    var retryCache = SafeFiles.Under(directory, "retry");
    Task<string> Retry() => interrupted.VerifiedFileAsync(package, retryCache, null, default, url => new Uri(url));
    try { await Retry(); throw new Exception("Accepted a truncated stream."); }
    catch (DownloadInterruptedException) { }
    var saved = SafeFiles.Under(retryCache, package.Sha256 + ".part");
    Check(stalled.Calls == 3 && File.ReadAllBytes(saved).SequenceEqual(data[..2]) &&
        !File.Exists(SafeFiles.Under(retryCache, package.Sha256 + ".zip")), "An incomplete download was lost or published.");
    stalled.Online = true;
    Check(File.ReadAllBytes(await Retry()).SequenceEqual(data) && stalled.Calls == 4 && !File.Exists(saved),
        "A later attempt did not resume and verify the saved data.");
    using var output = new MemoryStream();
    try { await Downloads.CopyLimitedAsync(new MemoryStream(data), output, 3, null, default); throw new Exception("Oversized copy succeeded."); }
    catch (InvalidDataException) { }
    Check(output.Length <= 3, "The copy limit was exceeded.");
}

sealed class ResumeHandler(byte[] data, string partial) : HttpMessageHandler
{
    public int Calls { get; private set; }
    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
    {
        var offset = request.Headers.Range?.Ranges.Single().From ?? 0;
        if (offset != (Calls == 1 ? 2 : 0)) throw new Exception("Unexpected range.");
        ++Calls;
        if (Calls == 2)
        {
            if (!File.ReadAllBytes(partial).SequenceEqual(data[..2])) throw new Exception("The partial download was lost.");
            return Task.FromResult(new HttpResponseMessage(System.Net.HttpStatusCode.RequestedRangeNotSatisfiable));
        }
        var response = new HttpResponseMessage { Content = new ByteArrayContent(Calls == 1 ? data[..2] : data) };
        response.Content.Headers.ContentLength = null;
        return Task.FromResult(response);
    }
}

sealed class StallHandler(byte[] data) : HttpMessageHandler
{
    public bool Online { get; set; }
    public int Calls { get; private set; }
    protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken token)
    {
        var offset = request.Headers.Range?.Ranges.Single().From ?? 0;
        if (offset != (Calls++ == 0 ? 0 : 2)) throw new Exception("Incorrect resume offset.");
        var response = new HttpResponseMessage();
        if (offset != 0) response.StatusCode = System.Net.HttpStatusCode.PartialContent;
        response.Content = Online ? new ByteArrayContent(data[2..]) : new StreamContent(new StalledStream(data[(int)offset..2]));
        response.Content.Headers.ContentLength = data.Length - offset;
        if (offset != 0) response.Content.Headers.ContentRange = new(offset, data.Length - 1, data.Length);
        return Task.FromResult(response);
    }

    private sealed class StalledStream(byte[] prefix) : MemoryStream(prefix)
    {
        public override ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken token = default) =>
            Position == Length ? ValueTask.FromException<int>(new TaskCanceledException("Read timed out.")) : base.ReadAsync(buffer, token);
    }
}

sealed record ReleaseFixture(string Archive, byte[] Manifest, byte[] Data);
sealed class InterruptedCommit : Exception;
