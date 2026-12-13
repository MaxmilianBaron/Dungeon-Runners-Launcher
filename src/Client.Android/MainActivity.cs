using global::Android;
using global::Android.App;
using global::Android.Content;
using global::Android.Content.PM;
using global::Android.Graphics;
using global::Android.Graphics.Drawables;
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

[Activity(Name = "com.aardvarkland.dungeonrunners.MainActivity", Label = "Dungeon Runners", MainLauncher = true, Exported = true,
    ConfigurationChanges = ConfigChanges.Orientation | ConfigChanges.ScreenSize | ConfigChanges.KeyboardHidden | ConfigChanges.UiMode)]
public sealed class MainActivity : Activity
{
    private readonly Downloads downloads = new();
    private readonly SemaphoreSlim gate = new(1);
    private CancellationTokenSource? operation;
    private Installer installer = null!;
    private LinearLayout body = null!;
    private LinearLayout banner = null!;
    private LinearLayout panel = null!;
    private LinearLayout actions = null!;
    private TextView status = null!;
    private TextView detail = null!;
    private TextView path = null!;
    private ProgressBar progress = null!;
    private ImageView artwork = null!;
    private ImageView logo = null!;
    private LinearLayout links = null!;
    private Button primary = null!;
    private Button update = null!;
    private Button cancel = null!;
    private Typeface? font;
    private Bitmap? artBitmap;
    private CancellationTokenSource? slides;
    private int artIndex;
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
    private readonly Color gold = Color.Rgb(235, 195, 108);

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
        if (!OperatingSystem.IsAndroidVersionAtLeast(28)) return false;
        using var runtime = Java.Lang.Class.ForName("com.termux.x11.GameRuntimeService");
        using var activity = Java.Lang.Class.FromType(typeof(Activity));
        using var resume = runtime.GetMethod("resumeSession", activity);
        using var result = resume.Invoke(null, this);
        if (result is not Java.Lang.Boolean resumed || !resumed.BooleanValue()) return false;
        FinishAndRemoveTask();
        return true;
    }

    private int Dp(float value) => (int)(value * Resources!.DisplayMetrics!.Density + .5f);

    private GradientDrawable Frame(bool button = false)
    {
        var shape = new GradientDrawable(GradientDrawable.Orientation.TopBottom, button
            ? new[] { Color.Rgb(127, 19, 10).ToArgb(), Color.Rgb(41, 4, 2).ToArgb(), Color.Rgb(81, 10, 5).ToArgb() }
            : new[] { Color.Argb(238, 22, 18, 12).ToArgb(), Color.Argb(238, 10, 9, 7).ToArgb() });
        shape.SetStroke(Dp(1), Color.Rgb(166, 129, 67));
        return shape;
    }

    private TextView Text(string value, float size = 16)
    {
        var view = new TextView(this) { Text = value, TextSize = size, Typeface = font, Gravity = GravityFlags.Center };
        view.SetTextColor(gold);
        return view;
    }

    private Button Button(string label, Func<Task> action)
    {
        var view = new Button(this) { Text = label, TextSize = 14, Typeface = font, Background = Frame(true) };
        view.SetAllCaps(false);
        view.SetTextColor(gold);
        view.SetMinWidth(0);
        view.SetMinimumWidth(0);
        view.SetPadding(Dp(4), Dp(4), Dp(4), Dp(4));
        view.Click += async (_, _) => { try { await action(); } catch (Exception error) { Say("Operation could not finish", error.Message); } };
        return view;
    }

    private void BuildView()
    {
        var screen = new FrameLayout(this);
        screen.SetFitsSystemWindows(true);
        using var backgroundStream = Assets!.Open("Art/AdBackground.png");
        screen.Background = Drawable.CreateFromStream(backgroundStream, null);
        var scroll = new ScrollView(this) { FillViewport = true };
        body = new LinearLayout(this) { Orientation = Orientation.Vertical };
        body.SetGravity(GravityFlags.Center);
        scroll.AddView(body, new ScrollView.LayoutParams(-1, -2));
        screen.AddView(scroll, new FrameLayout.LayoutParams(-1, -1));
        banner = new LinearLayout(this) { Orientation = Orientation.Vertical };
        panel = new LinearLayout(this) { Orientation = Orientation.Vertical };
        body.AddView(banner);
        body.AddView(panel);
        links = new LinearLayout(this);
        foreach (var link in new[] { ("Website", "https://play.dungeonrunnersreborn.com/"), ("Armory", "https://dr-armory.com/"), ("Discord", "https://discord.gg/hpXWhuS9Yj") })
            links.AddView(Button(link.Item1, () => { OpenUrl(link.Item2); return Task.CompletedTask; }), ButtonSlot(links));
        banner.AddView(links);
        logo = new ImageView(this);
        using (var stream = Assets.Open("Art/AdFrame_DRLogo.png")) logo.SetImageDrawable(Drawable.CreateFromStream(stream, null));
        logo.SetScaleType(ImageView.ScaleType.FitCenter);
        banner.AddView(logo);
        artwork = new ImageView(this) { Background = Frame() };
        artwork.SetAdjustViewBounds(true);
        artwork.SetPadding(Dp(1), Dp(1), Dp(1), Dp(1));
        artwork.SetScaleType(ImageView.ScaleType.FitCenter);
        banner.AddView(artwork);
        path = Text(root, 12);
        path.Visibility = ViewStates.Gone;
        panel.AddView(path);
        status = Text("Dungeon Runners", 20);
        detail = Text("Checking installation…", 14);
        panel.AddView(status, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(10) });
        panel.AddView(detail, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(5), BottomMargin = Dp(10) });
        progress = new ProgressBar(this, null, global::Android.Resource.Attribute.ProgressBarStyleHorizontal) { Max = 100, Visibility = ViewStates.Gone };
        panel.AddView(progress, new LinearLayout.LayoutParams(-1, Dp(6)));
        actions = new LinearLayout(this);
        primary = Button("Install", Primary);
        update = Button("Update", () => Run(UpdateAll));
        foreach (var button in new[] { primary, update }) actions.AddView(button, ButtonSlot(actions));
        panel.AddView(actions, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(12) });
        cancel = Button("Cancel", () => { operation?.Cancel(); return Task.CompletedTask; });
        cancel.Visibility = ViewStates.Gone;
        panel.AddView(cancel, new LinearLayout.LayoutParams(-1, Dp(48)) { TopMargin = Dp(8) });
        panel.AddView(Button("Diagnostics", () =>
        {
            StartActivity(new Intent().SetComponent(new ComponentName(PackageName!, "com.termux.x11.RuntimeReportActivity")));
            return Task.CompletedTask;
        }), new LinearLayout.LayoutParams(-1, Dp(48)) { TopMargin = Dp(8) });
        SetContentView(screen);
        FitLayout();
    }

    private LinearLayout.LayoutParams ButtonSlot(LinearLayout row) =>
        new(0, Dp(48), 1) { MarginStart = row.ChildCount == 0 ? 0 : Dp(6) };

    public override void OnConfigurationChanged(global::Android.Content.Res.Configuration configuration)
    {
        base.OnConfigurationChanged(configuration);
        if (body is not null) FitLayout();
    }

    private void FitLayout()
    {
        var metrics = Resources!.DisplayMetrics!;
        var wide = metrics.WidthPixels > metrics.HeightPixels && metrics.WidthPixels >= Dp(580);
        var inset = Dp(metrics.WidthPixels < Dp(360) ? 18 : 30);
        var gap = Dp(wide ? 24 : 14);
        body.Orientation = wide ? Orientation.Horizontal : Orientation.Vertical;
        body.SetPadding(inset, Dp(10), inset, Dp(10));
        banner.LayoutParameters = wide ? new LinearLayout.LayoutParams(0, -2, 1) : new LinearLayout.LayoutParams(-1, -2);
        panel.LayoutParameters = wide ? new LinearLayout.LayoutParams(0, -2, 1) { MarginStart = gap }
            : new LinearLayout.LayoutParams(-1, -2) { TopMargin = gap };
        logo.LayoutParameters = new LinearLayout.LayoutParams(-1, Dp(wide ? 54 : 86)) { TopMargin = Dp(10), BottomMargin = Dp(10) };
        var width = Math.Max(1, (metrics.WidthPixels - inset * 2 - (wide ? gap : 0)) / (wide ? 2 : 1));
        var height = Math.Min((int)(width * .53515625), (int)(metrics.HeightPixels * (wide ? .43 : .26)));
        artwork.LayoutParameters = new LinearLayout.LayoutParams((int)(height / .53515625), height) { Gravity = GravityFlags.CenterHorizontal };
    }

    private Bitmap ReadArt(int number)
    {
        using var stream = ApplicationContext!.Assets!.Open($"Art/Load_{number:00}.png");
        using var source = BitmapFactory.DecodeStream(stream) ?? throw new IOException("Artwork could not be loaded.");
        return Bitmap.CreateBitmap(source, 0, source.Height * 224 / 1024, source.Width, source.Height * 548 / 1024);
    }

    private async Task RotateArt(CancellationToken token)
    {
        try
        {
            while (!token.IsCancellationRequested)
            {
                if (artBitmap is not null || busy) await Task.Delay(5000, token);
                if (busy) continue;
                var number = artIndex % 24 + 1;
                var next = await Task.Run(() => ReadArt(number), token);
                if (token.IsCancellationRequested) { next.Dispose(); return; }
                artwork.SetImageBitmap(next);
                artBitmap?.Dispose();
                artBitmap = next;
                artIndex = number;
            }
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { }
        catch (Exception error) { global::Android.Util.Log.Warn("DungeonRunners", error.Message); }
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
        slides = new CancellationTokenSource();
        _ = RotateArt(slides.Token);
        if (busy || checking) return;
        try
        {
            await CheckInstallation();
            if (destroyed || IsFinishing || slides is null) return;
            if (firstResume)
            {
                firstResume = false;
                if (installed) readyHint = true;
                else if (!TouchRuntimeSupported) Say("Game runtime unavailable", "Playing requires Android 9 or later with ARMv7, ARM64 or x86-64 support.");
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
        slides?.Cancel();
        slides?.Dispose();
        slides = null;
        base.OnPause();
    }

    protected override void OnStop()
    {
        base.OnStop();
        if (artBitmap is null) return;
        artwork.SetImageBitmap(null);
        artBitmap.Dispose();
        artBitmap = null;
    }

    protected override void OnDestroy()
    {
        destroyed = true;
        operation?.Cancel();
        artBitmap?.Dispose();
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
        primary.Text = checking && firstResume ? "Checking…" : installed ? "Play" : "Install";
        primary.Enabled = !busy && !checking;
        update.Enabled = primary.Enabled && installed;
        update.Alpha = installed ? 1f : .45f;
        path.Visibility = installed || checking ? ViewStates.Gone : ViewStates.Visible;
        cancel.Visibility = busy ? ViewStates.Visible : ViewStates.Gone;
        actions.Visibility = busy ? ViewStates.Gone : ViewStates.Visible;
    }

    private sealed class ConnectionListener(Action refresh) : ConnectivityManager.NetworkCallback
    {
        public override void OnAvailable(Network network) => refresh();
        public override void OnLost(Network network) => refresh();
    }

    private bool Offline => connectivity is not null && connectivity.ActiveNetwork is null;

    private void RefreshHint()
    {
        if (!readyHint || !installed || busy || destroyed || slides is null) return;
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

    private IProgress<ProgressInfo> ProgressSink() => new UiProgress(value =>
    {
        Say(value.Phase, value.Total > 0 ? $"{value.Detail} · {value.Completed / 1048576d:F1} / {value.Total / 1048576d:F1} MB" : value.Detail);
        RunOnUiThread(() => { progress.Visibility = ViewStates.Visible; progress.Indeterminate = value.Total <= 0; if (value.Total > 0) progress.Progress = (int)Math.Clamp(value.Completed * 100d / value.Total, 0, 100); });
    });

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

    private async Task Run(Func<CancellationToken, Task> action, bool changesFiles = true)
    {
        if (!StorageReady)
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
        catch (OperationCanceledException) { Say("Cancelled", "Completed files and settings were preserved. You can retry."); }
        catch (HttpRequestException) when (Offline) { Say("Offline", "Connect to the internet and try again."); }
        catch (Exception error) { Say("Operation could not finish", error.Message); global::Android.Util.Log.Error("DungeonRunners", error.ToString()); }
        finally
        {
            busy = false;
            operation.Dispose();
            operation = null;
            try
            {
                if (!destroyed && !IsFinishing)
                {
                    progress.Visibility = ViewStates.Gone;
                    if (changesFiles) await CheckInstallation();
                    else RefreshButtons();
                }
            }
            finally { gate.Release(); }
        }
    }

    private async Task<byte[]> Latest(CancellationToken token)
    {
        var bytes = await downloads.ReadAsync(Catalog.Feed, 128 * 1024, value => Catalog.ValidateDownloadUrl(value), token);
        Catalog.Verify(bytes, ReleaseKey.PublicKey);
        manifest = bytes;
        return bytes;
    }

    private Task Primary() => ResumeSession() ? Task.CompletedTask : installed ? Run(Play, false) : Run(InstallGame);

    private async Task InstallGame(CancellationToken token)
    {
        RequireRuntime();
        Say("Checking game release", "Verifying the signed installation manifest…");
        var bytes = await Latest(token);
        var sink = ProgressSink();
        var result = await Task.Run(() => installer.ApplyAsync(root, bytes, downloads.PackageAsync, sink, token), token);
        Say("Game installed", $"Client {result.Version}. Preparing game requirements…");
        await PrepareTouchRuntime(token, false);
    }

    private void RequireRuntime()
    {
        if (!TouchRuntimeSupported) throw new IOException("Playing requires Android 9 or later with ARMv7, ARM64 or x86-64 support. This device has no compatible game runtime.");
    }

    private async Task UpdateAll(CancellationToken token)
    {
        Say("Checking for updates", "Checking the game and launcher on GitHub…");
        var sink = ProgressSink();
        var result = await Task.Run(async () => await installer.ApplyAsync(root, await Latest(token), downloads.PackageAsync, sink, token), token);
        await RemoveUnsupportedAddons(token);
        var apk = await AndroidUpdates.CheckAsync(ApplicationInfo!.SourceDir!, downloads, token);
        if (apk is { Available: true })
        {
            var downloaded = await downloads.VerifiedFileAsync(apk.Package, CacheDir!.CanonicalPath, sink, token, AndroidUpdates.ValidateUrl);
            ApkUpdates.Install(this, downloaded);
            Say("Launcher update ready", "Allow installation if requested, then confirm the Android installation dialog.");
        }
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
        var cachedRelease = manifest;
        Task<byte[]> AcquireManifest(CancellationToken ct) => cachedRelease is not null
            ? Task.FromResult(cachedRelease) : downloads.ReadManifestAsync(ct);
        await Task.Run(() => installer.PreparePlayAsync(root, AcquireManifest, token), token);
        await RemoveUnsupportedAddons(token);
        await PrepareTouchRuntime(token, true);
    }

    private bool TouchRuntimeSupported => AndroidTouchRuntime.Supported((int)Build.VERSION.SdkInt, Build.SupportedAbis ?? Array.Empty<string>());

    private async Task PrepareTouchRuntime(CancellationToken token, bool play)
    {
        var profile = AndroidTouchRuntime.Profile((int)Build.VERSION.SdkInt, Build.SupportedAbis ?? Array.Empty<string>())
            ?? throw new IOException("This device has no compatible game runtime.");
        await AndroidTouchRuntime.PrepareDataAsync(FilesDir!.CanonicalPath, profile, downloads, ProgressSink(), token);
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
