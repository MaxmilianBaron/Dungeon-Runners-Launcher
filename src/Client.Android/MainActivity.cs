using global::Android;
using global::Android.App;
using global::Android.Content;
using global::Android.Content.PM;
using global::Android.Graphics;
using global::Android.OS;
using global::Android.Provider;
using global::Android.Views;
using global::Android.Widget;
using DungeonRunners.Client;
using DungeonRunners.Launcher;
using ConnectivityManager = global::Android.Net.ConnectivityManager;
using Network = global::Android.Net.Network;
using Path = System.IO.Path;
using OperationCanceledException = System.OperationCanceledException;

namespace DungeonRunners.Android;

[Activity(Name = "com.aardvarkland.dungeonrunners.MainActivity", MainLauncher = true, Exported = true,
    Label = "Dungeon Runners",
    ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.ScreenLayout
        | ConfigChanges.SmallestScreenSize | ConfigChanges.KeyboardHidden | ConfigChanges.UiMode)]
public sealed partial class MainActivity : Activity
{
    private readonly Downloads downloads = new();
    private readonly SemaphoreSlim gate = new(1);
    private CancellationTokenSource? operation;
    private AlertDialog? cancelDialog;
    private Installer installer = null!;
    private bool inForeground;
    private bool busy;
    private bool checking;
    private bool firstResume = true;
    private bool readyHint;
    private ConnectivityManager? connectivity;
    private ConnectionListener? connection;
    private byte[]? manifest;
    private string root = "";
    private bool installed;
    private bool destroyed;
    private Func<CancellationToken, Task>? pendingStorage;
    private bool pendingStorageChanges;
    protected override void OnCreate(Bundle? state)
    {
        base.OnCreate(state);
        if (ResumeSession()) return;
        connectivity = GetSystemService(ConnectivityService) as ConnectivityManager;
        root = Path.Combine(global::Android.OS.Environment.ExternalStorageDirectory!.CanonicalPath, "Download", "Dungeon Runners");
        installer = new Installer(ReleaseKey.PublicKey, Guard, availableSpace: directory => { using var storage = new StatFs(directory); return storage.AvailableBytes; });
        font = Typeface.CreateFromAsset(Assets, "Fonts/SourceSerif4-Regular.otf");
        BuildView();
    }

    private bool ResumeSession()
    {
        using var runtime = Java.Lang.Class.ForName("com.termux.x11.GameRuntimeService");
        using var activity = Java.Lang.Class.FromType(typeof(Activity));
        using var resume = runtime.GetMethod("resumeSession", activity);
        using var result = resume.Invoke(null, this);
        if (result is not Java.Lang.Boolean resumed || !resumed.BooleanValue()) return false;
        FinishAndRemoveTask();
        return true;
    }

    protected override async void OnResume()
    {
        base.OnResume();
        if (IsFinishing || destroyed) return;
        if (connectivity is not null)
        {
            connection = new ConnectionListener(() => RunOnUiThread(RefreshHint));
            connectivity.RegisterDefaultNetworkCallback(connection);
        }
        inForeground = true;
        artwork.Enabled = !busy;
        if (busy || checking) return;
        try
        {
            await CheckInstallation();
            if (destroyed || IsFinishing || !inForeground) return;
            if (firstResume)
            {
                firstResume = false;
                if (installed) readyHint = true;
                else if (!TouchRuntimeSupported) Say("Game runtime unavailable", "Playing requires Android 8 or later and a matching ARM or Intel build.");
                else Say("Android Installer", "Install the game to begin.");
                if (installed && TouchRuntimeSupported && (GetSharedPreferences("dungeon-controls", FileCreationMode.Private)!.GetInt("shaderPreparation", 0) < 2
                    || File.Exists(SafeFiles.Under(root, "Addons/Runtime/Addons.dll")) || AddonRemoval.Pending(root) || AndroidAddons.Pending(root)))
                {
                    await Run(PrepareInstallation);
                    return;
                }
            }
            RefreshHint();
            ResumeStorage();
            ApkUpdates.Resume(this);
        }
        catch (Exception error) { Say("Installation needs attention", error.Message); }
    }

    protected override void OnPause()
    {
        if (connection is not null)
        {
            connectivity!.UnregisterNetworkCallback(connection);
            connection = null;
        }
        inForeground = false;
        if (artwork is not null) artwork.Enabled = false;
        base.OnPause();
    }

    protected override void OnDestroy()
    {
        destroyed = true;
        cancelDialog?.Dismiss();
        operation?.Cancel();
        base.OnDestroy();
    }

    private bool StorageReady => OperatingSystem.IsAndroidVersionAtLeast(30)
        ? global::Android.OS.Environment.IsExternalStorageManager
        : CheckSelfPermission(Manifest.Permission.WriteExternalStorage) == Permission.Granted;

    private bool RequestStorage()
    {
        if (StorageReady) return true;
        Say("Storage access required", "Allow file access so the launcher and game runtime can share the game folder.");
        if (OperatingSystem.IsAndroidVersionAtLeast(30))
            StartActivity(new Intent(Settings.ActionManageAppAllFilesAccessPermission, global::Android.Net.Uri.Parse("package:" + PackageName)));
        else RequestPermissions(new[] { Manifest.Permission.WriteExternalStorage }, 1);
        return false;
    }

    private async void ResumeStorage()
    {
        if (!StorageReady || pendingStorage is null || destroyed) return;
        var action = pendingStorage;
        var changes = pendingStorageChanges;
        pendingStorage = null;
        try { await Run(action, changes); }
        catch (Exception error) { Say("Operation could not finish", error.Message); }
    }

    public override void OnRequestPermissionsResult(int requestCode, string[] permissions, Permission[] grantResults)
    {
        base.OnRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == 1) ResumeStorage();
    }

    private void Guard(string directory)
    {
        if (!StorageReady || SafeFiles.Root(directory) != SafeFiles.Root(root)) throw new IOException("Game folder access is unavailable.");
    }

    private async Task CheckInstallation()
    {
        checking = true;
        RefreshButtons();
        try
        {
            installed = StorageReady && await Task.Run(() =>
                File.Exists(Path.Combine(root, "DungeonRunners.exe")) && installer.InstalledManifest(root) is not null);
        }
        catch { installed = false; throw; }
        finally
        {
            checking = false;
            if (!destroyed) RefreshButtons();
        }
    }

    private void RefreshButtons()
    {
        artwork.Enabled = inForeground && !busy;
        primary.Text = checking && firstResume ? "Checking…" : installed ? "Play" : "Install";
        primary.Enabled = !busy && !checking;
        update.Enabled = primary.Enabled;
        actions.Alpha = busy || checking ? .45f : 1f;
        path.Visibility = installed || checking ? ViewStates.Gone : ViewStates.Visible;
        cancel.Visibility = busy ? ViewStates.Visible : ViewStates.Gone;
        diagnostics.Visibility = busy ? ViewStates.Gone : ViewStates.Visible;
        body.KeepScreenOn = busy;
    }

    private sealed class ConnectionListener(Action refresh) : ConnectivityManager.NetworkCallback
    {
        public override void OnAvailable(Network network) => refresh();
        public override void OnLost(Network network) => refresh();
    }

    private bool Offline => connectivity is not null && connectivity.ActiveNetwork is null;

    private void RefreshHint()
    {
        if (!readyHint || !installed || busy || destroyed || !inForeground) return;
        var offline = Offline;
        status.Text = offline ? "Offline" : "Dungeon Runners";
        detail.Text = offline ? "Connect to the internet to sign in or update." : "Ready to play.";
    }

    private void Say(string title, string message) => RunOnUiThread(() =>
    {
        if (destroyed) return;
        readyHint = false;
        status.Text = title;
        detail.Text = message;
    });

    private sealed class UiProgress(Action<ProgressInfo> display) : IProgress<ProgressInfo>
    {
        private long last;
        private string phase = "";
        public void Report(ProgressInfo value)
        {
            var now = System.Diagnostics.Stopwatch.GetTimestamp();
            if (value.Phase == phase && System.Diagnostics.Stopwatch.GetElapsedTime(last, now).TotalMilliseconds < 150 && value.Completed != value.Total) return;
            phase = value.Phase;
            last = now;
            display(value);
        }
    }

    private IProgress<ProgressInfo> ProgressSink()
    {
        var current = operation;
        return new UiProgress(value => RunOnUiThread(() =>
        {
            if (destroyed || current is null || current != operation || current.IsCancellationRequested) return;
            Say(value.Phase, value.Total > 0 ? $"{value.Detail} · {value.Completed / 1048576d:F1} / {value.Total / 1048576d:F1} MB" : value.Detail);
            progress.Visibility = ViewStates.Visible;
            progress.Indeterminate = value.Total <= 0;
            if (value.Total > 0) progress.Progress = (int)Math.Clamp(value.Completed * 100d / value.Total, 0, 100);
        }));
    }

    private async Task<bool> ConfirmRuntimeClosed()
    {
        using var type = Java.Lang.Class.ForName("com.termux.x11.GameRuntimeService");
        using var method = type.GetMethod("isActive");
        using var active = method.Invoke(null);
        if (active is Java.Lang.Boolean value && value.BooleanValue())
            throw new IOException("Exit the game before changing its files.");
        var preferences = GetPreferences(FileCreationMode.Private)!;
        if (!preferences.GetBoolean("runtimeOpened", false) || preferences.GetBoolean("runtimeManaged", false)) return true;
        var answer = new TaskCompletionSource<bool>();
        var dialog = new AlertDialog.Builder(this)!.SetTitle("Close the game first")!
            .SetMessage("Exit the game before changing its files. Android prevents the launcher from checking another app's processes.")!
            .SetPositiveButton("Game is closed", (_, _) => answer.TrySetResult(true))!
            .SetNegativeButton("Cancel", (_, _) => answer.TrySetResult(false))!.Create()!;
        dialog.DismissEvent += (_, _) => answer.TrySetResult(false);
        dialog.Show();
        var result = await answer.Task;
        if (result) preferences.Edit()!.PutBoolean("runtimeOpened", false)!.Apply();
        return result;
    }

    private Task ConfirmCancel()
    {
        var current = operation;
        if (current is null || current.IsCancellationRequested || cancelDialog is not null) return Task.CompletedTask;
        cancelDialog = new AlertDialog.Builder(this)!.SetTitle("Cancel this operation?")!
            .SetMessage("You can resume the download later.")!
            .SetNegativeButton("Continue", (_, _) => { })!
            .SetPositiveButton("Cancel", (_, _) => { if (operation == current) current.Cancel(); })!.Create()!;
        cancelDialog.DismissEvent += (_, _) => cancelDialog = null;
        cancelDialog.Show();
        return Task.CompletedTask;
    }

    private async Task Run(Func<CancellationToken, Task> action, bool changesFiles = true, bool requiresStorage = true)
    {
        if (requiresStorage && !StorageReady)
        {
            pendingStorage = action;
            pendingStorageChanges = changesFiles;
            RequestStorage();
            return;
        }
        if (!await gate.WaitAsync(0)) return;
        try { if (changesFiles && !await ConfirmRuntimeClosed()) { gate.Release(); return; } }
        catch { gate.Release(); throw; }
        busy = true;
        operation = new CancellationTokenSource();
        RefreshButtons();
        try { await action(operation.Token); }
        catch (OperationCanceledException) when (operation.IsCancellationRequested) { Say("Cancelled", "Completed files and settings were preserved. You can retry."); }
        catch (Exception error) when (error is DownloadInterruptedException or OperationCanceledException or TimeoutException or HttpRequestException { StatusCode: null })
        {
            Say(Offline ? "Offline" : "Connection interrupted", "Check your connection and retry. Downloaded data is saved.");
        }
        catch (HttpRequestException) when (Offline) { Say("Offline", "Connect to the internet and try again."); }
        catch (Exception error) { Say("Operation could not finish", error.Message); global::Android.Util.Log.Error("DungeonRunners", error.ToString()); }
        finally
        {
            busy = false;
            cancelDialog?.Dismiss();
            operation.Dispose();
            operation = null;
            try
            {
                if (!destroyed && !IsFinishing)
                {
                    progress.Visibility = ViewStates.Invisible;
                    if (changesFiles) await CheckInstallation();
                    else RefreshButtons();
                }
            }
            finally { gate.Release(); }
        }
    }

    private async Task<InstallResult> ApplyLatest(IProgress<ProgressInfo> sink, CancellationToken token)
    {
        var (bytes, _) = await downloads.VerifiedManifestAsync(ReleaseKey.PublicKey, token);
        manifest = bytes;
        return await Task.Run(() => installer.ApplyAsync(root, bytes, downloads.PackageAsync, sink, token), token);
    }

    private Task Primary()
    {
        if (ResumeSession()) return Task.CompletedTask;
        return installed ? Run(Play, false) : Run(InstallGame);
    }

    private async Task InstallGame(CancellationToken token)
    {
        RequireRuntime();
        Say("Checking game release", "Verifying the signed installation manifest…");
        var result = await ApplyLatest(ProgressSink(), token);
        Say("Game installed", $"Client {result.Version}. Preparing game requirements…");
        await PrepareTouchRuntime(token, false);
    }

    private void RequireRuntime()
    {
        if (!TouchRuntimeSupported) throw new IOException("Playing requires Android 8 or later and a matching ARM or Intel build. This device has no compatible game runtime.");
    }

    private async Task UpdateAll(CancellationToken token)
    {
        Say("Checking for updates", installed ? "Checking the game and launcher on GitHub…" : "Checking the Android launcher on GitHub…");
        var sink = ProgressSink();
        InstallResult? result = null;
        if (installed)
        {
            result = await ApplyLatest(sink, token);
            await RemoveUnsupportedAddons(token);
        }
        var apk = await AndroidUpdates.CheckAsync(ApplicationInfo!.SourceDir!, downloads, token, UpdateProfile);
        if (apk is { Available: true })
        {
            var downloaded = await downloads.VerifiedFileAsync(apk.Package, CacheDir!.CanonicalPath, sink, token, AndroidUpdates.ValidateUrl);
            token.ThrowIfCancellationRequested();
            ApkUpdates.Install(this, downloaded);
            Say("Launcher update ready", "Allow installation if requested, then confirm the Android installation dialog.");
        }
        else if (result is null)
            Say(apk is null ? "No launcher release found" : "Launcher up to date", "Choose Install to download or resume the game.");
        else
        {
            Say("Up to date", $"Game and launcher checked. Updated files: {result.ChangedFiles}." + (apk is null ? " No Android APK release is published yet." : ""));
            if (TouchRuntimeSupported) await PrepareTouchRuntime(token, false);
        }
    }

    private async Task PrepareInstallation(CancellationToken token)
    {
        await RemoveUnsupportedAddons(token);
        await PrepareTouchRuntime(token, false);
    }

    private async Task RemoveUnsupportedAddons(CancellationToken token)
    {
        if (!File.Exists(SafeFiles.Under(root, "Addons/Runtime/Addons.dll")) && !AddonRemoval.Pending(root) && !AndroidAddons.Pending(root)) return;
        if (!await ConfirmRuntimeClosed()) throw new OperationCanceledException(token);
        var sink = ProgressSink();
        await Task.Run(() => new AddonRemoval(Guard).RunAsync(root, downloads, () => { }, sink, token), token);
        Say("Addons uninstalled", "Settings, history and game files were preserved.");
    }

    private async Task Play(CancellationToken token)
    {
        RequireRuntime();
        using var runtime = Java.Lang.Class.ForName("com.termux.x11.GameRuntimeService");
        using var active = runtime.GetMethod("isActive");
        using var stopping = runtime.GetMethod("isStopping");
        for (var attempt = 0; ; attempt++)
        {
            using var state = active.Invoke(null);
            if (state is not Java.Lang.Boolean value || !value.BooleanValue()) break;
            using var closing = stopping.Invoke(null);
            if (closing is not Java.Lang.Boolean ending || !ending.BooleanValue())
            {
                if (ResumeSession()) return;
                throw new IOException("A game session is already running.");
            }
            if (attempt >= 150) throw new IOException("The previous game session is still closing. Please retry.");
            Say("Closing previous game", "Starting when cleanup finishes…");
            await Task.Delay(100, token);
        }
        Say("Starting Dungeon Runners", "Verifying game files…");
        progress.Indeterminate = true;
        progress.Visibility = ViewStates.Visible;
        var acquireManifest = downloads.ManifestSource(manifest);
        await Task.Run(() => installer.PreparePlayAsync(root, acquireManifest, token), token);
        await RemoveUnsupportedAddons(token);
        await PrepareTouchRuntime(token, true);
    }

    // Updates follow the hardware. Play follows the profiles actually
    // present in this APK, which may be an older or family-specific build.
    private static string? UpdateProfile => AndroidTouchRuntime.Profile((int)Build.VERSION.SdkInt,
        Build.SupportedAbis ?? Array.Empty<string>(), true, System.Environment.SystemPageSize);

    private string? TouchProfile => AndroidTouchRuntime.InstalledProfile((int)Build.VERSION.SdkInt,
        Build.SupportedAbis ?? Array.Empty<string>(), System.Environment.SystemPageSize,
        folder => Assets?.List(folder)?.Contains("files.json") == true);

    private bool TouchRuntimeSupported => TouchProfile is not null;

    private async Task PrepareTouchRuntime(CancellationToken token, bool play)
    {
        var profile = TouchProfile
            ?? throw new IOException("This device has no compatible game runtime.");
        await AndroidTouchRuntime.PrepareDataAsync(FilesDir!.CanonicalPath, profile, downloads, ProgressSink(), token, intel32: profile == "x86");
        if (!AndroidTouchRuntime.RequirementsReady(FilesDir!.CanonicalPath, root, profile))
            await downloads.VerifiedFileAsync(Dependencies.DirectX, Path.Combine(FilesDir.CanonicalPath, "game-runtime/downloads"), ProgressSink(), token, Dependencies.ValidateUrl);
        token.ThrowIfCancellationRequested();
        GetPreferences(FileCreationMode.Private)!.Edit()!.PutBoolean("runtimeOpened", play)!.PutBoolean("runtimeManaged", true)!.Apply();
        var start = new Intent().SetComponent(new ComponentName(PackageName!, AndroidTouchRuntime.Activity));
        start.AddFlags(ActivityFlags.NewTask);
        start.PutExtra("play", play);
        start.PutExtra("root", root);
        start.PutExtra("profile", profile);
        StartActivity(start);
        if (play) FinishAndRemoveTask();
    }

    private void OpenUrl(string url)
    {
        try { StartActivity(new Intent(Intent.ActionView, global::Android.Net.Uri.Parse(url))); }
        catch (ActivityNotFoundException) { Say("Browser unavailable", url); }
    }
}
