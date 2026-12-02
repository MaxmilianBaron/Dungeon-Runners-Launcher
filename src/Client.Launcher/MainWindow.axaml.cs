using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Net.Http;
using System.Text;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Threading;
using Avalonia.Animation;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.VisualTree;
using DungeonRunners.Client;

namespace DungeonRunners.Launcher;

public partial class MainWindow : Window
{
    private readonly Downloads downloads = new();
    private readonly Installer installer = new(ReleaseKey.PublicKey, EnsureClosed);
    private readonly WindowsMediaSetup windowsMedia = new();
    private readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromSeconds(2) };
    private readonly DispatcherTimer artworkTimer = new() { Interval = TimeSpan.FromSeconds(5) };
    private readonly DispatcherTimer updateTimer = new() { Interval = TimeSpan.FromMinutes(5) };
    private int artworkIndex;
    private bool loadingArtwork;
    private ImageBrush ArtworkBack => (ImageBrush)ArtworkRear.Fill!;
    private ImageBrush ArtworkImage => (ImageBrush)ArtworkFront.Fill!;
    private bool closed;
    private bool quitRequested;
    private AddonUpdate? addonUpdate;
    private string? addonRoot;
    private string? addonCheckError;
    private LauncherUpdate? launcherUpdate;
    private string? launcherCheckError;
    private string? updateMessage;
    private string? updateDetail;
    private bool operationFailed;
    private bool applicationControlFailure;
    private WindowsMediaException? mediaFailure;
    private bool restartPending;
    private bool clientContentUpdate;
    private readonly bool preview;
    private readonly Func<bool> gameRunning;
    private readonly Action<string> openUrl;
    private readonly Func<string, bool, CancellationToken, Task>? addonAction;
    private sealed record AddonRow(TextBlock State, Button Install, Button Uninstall, Grid Layout, StackPanel Actions);
    private readonly Dictionary<string, AddonRow> addonRows = new();
    private byte[]? releaseBytes;
    private ClientManifest? release;
    private CancellationTokenSource? operation;
    private CancellationTokenSource? updateCheck;
    private bool ready;
    private bool committing;
    private ClientConflictException? conflict;
    private Func<CancellationToken, Task>? conflictAction;
    private bool conflictClose;
    private bool rememberedFolder;
    private int headerLayout = -1;
    private string Mode = "install";
    private sealed record MonitorChoice(string Id, string Label) { public override string ToString() => Label; }
    private string monitorSelection = "";
    private bool loadingMonitors;
    private sealed record GraphicsChoice(GraphicsBackendMode Mode, string Label) { public override string ToString() => Label; }
    private bool loadingGraphics;
    private string? graphicsRoot;
    private GraphicsBackendMode graphicsMode = GraphicsBackendMode.Auto;
    private string? graphicsError;
    private static string LocalData => Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData, Environment.SpecialFolderOption.DoNotVerify);

    public MainWindow() : this(false) { }

    public MainWindow(bool preview, Func<bool>? gameRunning = null, Action<string>? openUrl = null, Func<string, bool, CancellationToken, Task>? addonAction = null)
    {
        this.preview = preview;
        this.gameRunning = gameRunning ?? GameLaunch.IsRunning;
        this.openUrl = openUrl ?? (url => { using var process = Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); });
        this.addonAction = addonAction;
        InitializeComponent();
        GraphicsMode.ItemsSource = new[] { new GraphicsChoice(GraphicsBackendMode.Auto, "Auto"), new GraphicsChoice(GraphicsBackendMode.Standard, "Standard"), new GraphicsChoice(GraphicsBackendMode.DgVoodoo, "dgVoodoo") };
        GraphicsPanel.IsVisible = GraphicsBackend.SupportsSelection;
        if (!GraphicsPanel.IsVisible)
        {
            Grid.SetColumn(GraphicsPanel, 0);
            Grid.SetRow(GraphicsPanel, 0);
            SettingsPanel.ColumnDefinitions = new ColumnDefinitions("*");
            SettingsPanel.RowDefinitions = new RowDefinitions("Auto");
        }
        BuildAddonList();
        AddonsPanel.SizeChanged += (_, _) => UpdateAddonLayout();
        var folder = Path.Combine(LocalData, "Dungeon Runners");
        if (preview) folder = Path.Combine(Path.GetTempPath(), "Dungeon-Runners-Preview");
        try
        {
            if (!preview && InstallationLocation.Read() is { } saved)
            {
                folder = saved;
                rememberedFolder = true;
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
        if (!preview && LauncherExecutable.Path is string executable)
        {
            var installed = Shortcuts.FindInstallation(executable);
            if (installed is not null) { folder = installed; rememberedFolder = true; }
        }
        Folder.Text = folder;
        monitorSelection = preview ? "" : GameDisplay.Read();
        Status.PropertyChanged += (_, e) => { if (e.Property == TextBlock.TextProperty) RefreshStatusVisibility(); };
        Detail.PropertyChanged += (_, e) => { if (e.Property == TextBlock.TextProperty) RefreshStatusVisibility(); };
        PageScroll.SizeChanged += (_, _) => RevealStartupHelp();
        ContentGrid.SizeChanged += (_, _) => UpdateResponsiveLayout();
        ArtworkHost.SizeChanged += (_, _) => ArtworkFrame.MaxHeight = Math.Max(244, ArtworkHost.Bounds.Width * 548 / 1024 + 4);
        ScalingChanged += (_, _) => { if (IsVisible) FitToScreen(); };
        ready = true;
        timer.Tick += (_, _) => RefreshActions();
        artworkTimer.Tick += async (_, _) =>
        {
            if (WindowState != WindowState.Minimized && !AddonsPanel.IsVisible)
                await AdvanceArtworkAsync();
        };
        updateTimer.Tick += async (_, _) =>
        {
            if (!preview && operation is null) await CheckInBackgroundAsync();
        };
        RefreshActions();
    }

    private async void OnLoaded(object? sender, EventArgs e)
    {
        RefreshMonitors();
        Screens.Changed += MonitorsChanged;
        FitToScreen();
        timer.Start();
        await AdvanceArtworkAsync();
        if (closed) return;
        artworkTimer.Start();
        if (!preview) updateTimer.Start();
        if (preview)
        {
            Status.Text = "Ready to install";
            Detail.Text = "";
            VersionLabel.Text = "Client 666 · Release 1.0.1";
            return;
        }
        ShowReady();
        try
        {
            var root = SafeFiles.Root(Folder.Text!);
            await LauncherReplacement.RecoverAsync(root);
            if (closed) return;
            GameTaskbar.ConfigureExisting(root);
            if (LauncherReplacement.ReadResult(root) is { } result)
            {
                if (result.Success && GameLaunch.IsInstalled(root))
                    await CompleteLauncherUpdateAsync(root);
                else
                {
                    updateMessage = result.Success ? "Launcher updated" : "Launcher update failed";
                    updateDetail = result.Message;
                    ShowReady();
                }
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or System.Text.Json.JsonException or Win32Exception or System.Runtime.InteropServices.COMException)
        {
            Detail.Text = error.Message;
        }
        await CheckInBackgroundAsync();
    }

    private Task CompleteLauncherUpdateAsync(string root) => RunAsync(async token =>
    {
        ClientCompatibility.Require(root, ClientCompatibility.Read(SafeFiles.Under(root, "DungeonRunners.exe")), ClientCompatibility.Installed);
        await EnsureRequirementsAsync(root, token);
        updateMessage = "Launcher updated";
        updateDetail = "Game requirements checked.";
    });

    private void FitToScreen()
    {
        if (closed || WindowState != WindowState.Normal) return;
        if ((Screens.ScreenFromWindow(this) ?? Screens.Primary) is { } screen)
        {
            var chrome = FrameSize is Size frame ? new Size(Math.Max(0, frame.Width - ClientSize.Width), Math.Max(0, frame.Height - ClientSize.Height)) : default;
            var width = Math.Max(1, screen.WorkingArea.Width / screen.Scaling - chrome.Width);
            var height = Math.Max(1, screen.WorkingArea.Height / screen.Scaling - chrome.Height);
            MinWidth = Math.Min(320, width); MinHeight = Math.Min(240, height);
            Width = Math.Min(Width, width); Height = Math.Min(Height, height);
            var right = Math.Max(screen.WorkingArea.X, screen.WorkingArea.Right - (int)Math.Ceiling((Width + chrome.Width) * screen.Scaling));
            var bottom = Math.Max(screen.WorkingArea.Y, screen.WorkingArea.Bottom - (int)Math.Ceiling((Height + chrome.Height) * screen.Scaling));
            Position = new PixelPoint(Math.Clamp(Position.X, screen.WorkingArea.X, right), Math.Clamp(Position.Y, screen.WorkingArea.Y, bottom));
        }
    }

    private IReadOnlyList<GameMonitor> GameMonitors()
    {
        if (preview) return new[] { new GameMonitor("preview-small", "Monitor 1", new(0, 0, 1920, 1080), new(0, 0, 1920, 1040), true), new GameMonitor("preview-wide", "Monitor 2", new(1920, 0, 5120, 1440), new(1920, 0, 5120, 1400), false) };
        if (OperatingSystem.IsWindows()) return WindowsGameDisplay.Monitors();
        if (OperatingSystem.IsLinux()) return LinuxGameDisplay.Monitors();
        return Array.Empty<GameMonitor>();
    }

    private void RefreshMonitors()
    {
        DisplayPanel.IsVisible = preview || OperatingSystem.IsWindows() || OperatingSystem.IsLinux();
        SettingsPanel.IsVisible = DisplayPanel.IsVisible || GraphicsPanel.IsVisible;
        UpdateResponsiveLayout();
        if (!DisplayPanel.IsVisible) return;
        var monitors = GameMonitors();
        var choices = new List<MonitorChoice> { new("", "Use game settings") };
        choices.AddRange(monitors.Select(monitor => new MonitorChoice(monitor.Id, monitor.ToString())));
        var selected = choices.FirstOrDefault(choice => choice.Id == monitorSelection);
        if (selected is null && GameDisplay.Resolve(monitorSelection, monitors) is { } fallback)
        {
            selected = new(monitorSelection, fallback + " (saved monitor unavailable)");
            choices.Add(selected);
        }
        loadingMonitors = true;
        try { GameMonitor.ItemsSource = choices; GameMonitor.SelectedItem = selected ?? choices[0]; }
        finally { loadingMonitors = false; }
        GameMonitor.IsEnabled = operation is null && monitors.Count > 0;
        MonitorHint.Text = monitors.Count == 0 ? "Monitor selection needs X11/XWayland on Linux."
            : monitorSelection.Length == 0 ? "Uses the game's saved display settings."
            : selected?.Label.Contains("unavailable", StringComparison.Ordinal) == true ? "Saved monitor unavailable; using the primary monitor."
            : "Windowed mode; fits the game to this monitor.";
    }

    private void MonitorChanged(object? sender, SelectionChangedEventArgs e)
    {
        if (loadingMonitors || GameMonitor.SelectedItem is not MonitorChoice choice) return;
        try
        {
            if (!preview) GameDisplay.Save(choice.Id);
            monitorSelection = choice.Id;
            RefreshMonitors();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Status.Text = "Monitor selection could not be saved"; Detail.Text = error.Message; }
    }

    private void MonitorsChanged(object? sender, EventArgs e) => RefreshMonitors();

    private void RefreshGraphics(bool force = false)
    {
        if (!GraphicsPanel.IsVisible) return;
        var root = Folder.Text ?? "";
        if (force || graphicsRoot != root)
        {
            graphicsRoot = root;
            graphicsError = null;
            try { if (!preview) graphicsMode = GraphicsBackend.Read(SafeFiles.Root(root)); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or System.Text.Json.JsonException)
            {
                graphicsError = error.Message;
            }
        }
        loadingGraphics = true;
        try { GraphicsMode.SelectedIndex = graphicsError is null ? graphicsMode switch { GraphicsBackendMode.Auto => 0, GraphicsBackendMode.Standard => 1, GraphicsBackendMode.DgVoodoo => 2, _ => -1 } : -1; }
        finally { loadingGraphics = false; }
        GraphicsHint.Text = graphicsError ?? (gameRunning() ? "Close Dungeon Runners to change graphics."
            : graphicsMode == GraphicsBackendMode.Auto ? GraphicsBackend.Resolve(graphicsMode) == GraphicsBackendMode.DgVoodoo ? "Auto: dgVoodoo for Windows on ARM." : "Auto: Standard graphics."
            : graphicsMode == GraphicsBackendMode.DgVoodoo ? "Compatibility renderer. Addons and settings are kept."
            : "Standard graphics. Updates keep your choice.");
    }

    private async void GraphicsChanged(object? sender, SelectionChangedEventArgs e)
    {
        if (!GraphicsBackend.SupportsSelection || !ready || loadingGraphics || GraphicsMode.SelectedItem is not GraphicsChoice choice) return;
        if (operation is not null || conflict is not null || gameRunning()) { RefreshGraphics(); return; }
        if (preview) { graphicsMode = choice.Mode; RefreshGraphics(); return; }
        if (choice.Mode == graphicsMode && graphicsError is null) return;
        await RunAsync(async token =>
        {
            var root = SafeFiles.Root(Folder.Text ?? "");
            var progress = new Progress<ProgressInfo>(p =>
            {
                Status.Text = p.Phase; Detail.Text = p.Detail;
                Progress.IsIndeterminate = p.Total <= 0;
                Progress.Value = p.Total > 0 ? p.Completed * 100.0 / p.Total : 0;
            });
            await Task.Run(() => new GraphicsBackend(EnsureClosed).SetAsync(root, choice.Mode, downloads, progress, token,
                () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; })), token);
            updateMessage = choice.Label + " selected";
            updateDetail = "Graphics choice, addons and settings are kept during updates.";
        });
    }

    private async Task CheckInBackgroundAsync()
    {
        if (preview || closed || operation is not null || conflict is not null || updateCheck is not null) return;
        updateCheck = new CancellationTokenSource(TimeSpan.FromSeconds(25));
        var root = Folder.Text;
        try
        {
            var bytes = await downloads.ReadManifestAsync(updateCheck.Token);
            var manifest = Catalog.Verify(bytes, ReleaseKey.PublicKey);
            if (closed || operation is not null || conflict is not null || Folder.Text != root) return;
            releaseBytes = bytes; release = manifest;
            VersionLabel.Text = "Client 666 · Release " + manifest.Version;
            RefreshActions();
            await CheckAddonsAsync(updateCheck.Token);
            await CheckLauncherAsync(updateCheck.Token);
            if (closed || operation is not null || conflict is not null || Folder.Text != root) return;
            ShowReady();
        }
        catch (Exception e) when (e is IOException or InvalidDataException or HttpRequestException or OperationCanceledException or ArgumentException or InvalidOperationException or KeyNotFoundException or System.Text.Json.JsonException)
        {
            if (closed || operation is not null || conflict is not null || Folder.Text != root) return;
            addonCheckError = "Could not check updates. Select Update to retry.";
            RefreshActions();
            ShowReady();
            if (release is null && Mode != "play" && !(rememberedFolder && InstallationPanel.IsVisible)) Status.Text = "Update check unavailable";
        }
        finally { updateCheck.Dispose(); updateCheck = null; if (!closed) RefreshActions(); }
    }

    private async Task AdvanceArtworkAsync()
    {
        if (loadingArtwork || closed) return;
        loadingArtwork = true;
        try
        {
            var next = artworkIndex % 24 + 1;
            var bitmap = await Task.Run(() =>
            {
                using var stream = AssetLoader.Open(new Uri($"avares://DungeonRunnersLauncher/Assets/Load_{next:00}.png"));
                return new Bitmap(stream);
            });
            if (closed) { bitmap.Dispose(); return; }
            if (ArtworkBack.Source != ArtworkImage.Source) (ArtworkBack.Source as IDisposable)?.Dispose();
            ArtworkBack.Source = ArtworkImage.Source ?? bitmap;
            ArtworkImage.Source = bitmap;
            if (artworkIndex != 0)
            {
                ArtworkFront.Transitions = null;
                ArtworkFront.Opacity = 0;
                ArtworkFront.Transitions = new Transitions { new DoubleTransition { Property = OpacityProperty, Duration = TimeSpan.FromMilliseconds(450) } };
                ArtworkFront.Opacity = 1;
            }
            artworkIndex = next;
        }
        finally { loadingArtwork = false; }
    }

    private async Task FetchAsync(CancellationToken token)
    {
        Status.Text = "Checking for updates";
        Detail.Text = "Connecting to the release service…";
        var bytes = await downloads.ReadManifestAsync(token);
        var manifest = Catalog.Verify(bytes, ReleaseKey.PublicKey);
        releaseBytes = bytes;
        release = manifest;
        VersionLabel.Text = "Client 666 · Release " + release.Version;
    }

    private async Task CheckLauncherAsync(CancellationToken token)
    {
        launcherUpdate = null; launcherCheckError = null;
        try
        {
            var executable = LauncherExecutable.Path;
            launcherUpdate = await LauncherUpdates.CheckAsync(executable, downloads, token);
        }
        catch (Exception error) when (!token.IsCancellationRequested && error is IOException or InvalidDataException or HttpRequestException or System.Text.Json.JsonException or InvalidOperationException or KeyNotFoundException or OperationCanceledException)
        {
            launcherCheckError = "Launcher update check unavailable. Select Update to retry.";
        }
        token.ThrowIfCancellationRequested();
    }

    private async Task CheckAddonsAsync(CancellationToken token)
    {
        var selection = Folder.Text;
        var root = SafeFiles.Root(selection ?? "");
        AddonUpdate? result = null;
        string? error = null;
        try { result = await AddonBridge.CheckAsync(root, downloads, token); }
        catch (Exception e) when (!token.IsCancellationRequested && e is IOException or InvalidDataException or HttpRequestException or System.Text.Json.JsonException or InvalidOperationException or KeyNotFoundException or OperationCanceledException)
        {
            error = "Addon update check unavailable. Select Addons to retry.";
        }
        token.ThrowIfCancellationRequested();
        if (closed || Folder.Text != selection) return;
        addonRoot = selection; addonUpdate = result; addonCheckError = error;
    }

    private byte[]? LocalManifest()
    {
        if (string.IsNullOrWhiteSpace(Folder.Text)) return null;
        var path = SafeFiles.Under(SafeFiles.Root(Folder.Text), ".dr-client/manifest.json");
        if (!File.Exists(path)) return null;
        if (new FileInfo(path).Length > 128 * 1024) throw new IOException("Saved manifest is too large.");
        var bytes = File.ReadAllBytes(path);
        Catalog.Verify(bytes, ReleaseKey.PublicKey);
        return bytes;
    }

    private static void SetActionAvailability(Button button, bool available, bool busy)
    {
        button.Classes.Set("operation-locked", available && busy);
        button.IsEnabled = available && !busy;
    }

    private void RefreshActions()
    {
        if (!ready) return;
        var busy = operation is not null || conflict is not null;
        var installed = false;
        var gamePresent = false;
        var running = false;
        var addonsPresent = false;
        var removalPending = false;
        string? addonFolder = null;
        OpenGameLog.IsVisible = false;
        string? installedVersion = null;
        try
        {
            var root = SafeFiles.Root(Folder.Text ?? "");
            addonFolder = root;
            gamePresent = File.Exists(SafeFiles.Under(root, "DungeonRunners.exe"));
            OpenGameLog.IsVisible = GameSession.LatestLog(root) is not null;
            addonsPresent = File.Exists(SafeFiles.Under(root, "Addons/Runtime/Addons.dll"));
            removalPending = AddonRemoval.Pending(root);
            installed = Catalog.Managed.Where(p => !Catalog.Seeds.Contains(p)).All(p =>
            {
                var file = new FileInfo(SafeFiles.Under(root, p));
                return file.Exists && file.Length > 0;
            });
            running = gameRunning();
            var installedManifest = installer.InstalledManifest(root);
            installedVersion = installedManifest?.Version;
            clientContentUpdate = installedManifest is not null && release is not null && !Installer.SameContent(installedManifest, release);
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or System.Text.Json.JsonException) { }
        Mode = installed ? "play" : "install";
        PaintUpdates(installedVersion);
        Primary.Content = Mode == "play" ? "Play" : "Install game";
        SetActionAvailability(Primary, Mode == "play" || !running && (releaseBytes is not null || preview), busy);
        SetActionAvailability(Update, !running, busy);
        SetActionAvailability(Repair, !running && gamePresent, busy);
        SetActionAvailability(Addons, true, busy);
        var selectedCount = 0;
        foreach (var addon in AddonCatalog.All)
        {
            var present = false;
            try { present = addonFolder is not null && AddonCatalog.Installed(addonFolder, addon); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
            if (present) ++selectedCount;
            var row = addonRows[addon.Id];
            row.State.Text = present ? "Installed" : "Not installed";
            row.Install.IsVisible = !present;
            row.Uninstall.IsVisible = present;
            var canChangeAddon = !running && installed && !removalPending;
            SetActionAvailability(row.Install, canChangeAddon, busy);
            SetActionAvailability(row.Uninstall, canChangeAddon, busy);
        }
        InstallAddons.IsVisible = selectedCount < AddonCatalog.All.Count && !removalPending;
        SetActionAvailability(InstallAddons, !running && installed && !removalPending, busy);
        UninstallAddons.IsVisible = addonsPresent || removalPending;
        SetActionAvailability(UninstallAddons, !running && (addonsPresent || removalPending), busy);
        AddonNotice.IsVisible = running;
        DesktopShortcut.IsEnabled = !busy;
        DesktopShortcut.IsVisible = Mode == "install";
        InstallationPanel.IsVisible = !gamePresent;
        Folder.IsEnabled = !busy;
        SetActionAvailability(Browse, true, busy);
        GameMonitor.IsEnabled = !busy && GameMonitors().Count > 0;
        RefreshGraphics();
        GraphicsMode.IsEnabled = GraphicsBackend.SupportsSelection && !busy && !running && graphicsError is null;
        RefreshStatusVisibility();
    }

    private void RefreshStatusVisibility()
    {
        var appControl = applicationControlFailure && Detail.Text == ApplicationControlHelp.Text;
        var media = mediaFailure is { } failure && Detail.Text == failure.Message;
        var guide = appControl || media;
        Detail.MaxHeight = guide ? double.PositiveInfinity : 44;
        Detail.TextTrimming = guide ? TextTrimming.None : TextTrimming.CharacterEllipsis;
        var reveal = appControl && !VerificationLinks.IsVisible || media && !MediaHelpLinks.IsVisible;
        VerificationLinks.IsVisible = appControl;
        MediaHelpLinks.IsVisible = media;
        Status.IsVisible = !string.IsNullOrWhiteSpace(Status.Text);
        Detail.IsVisible = !string.IsNullOrWhiteSpace(Detail.Text);
        StatusPanel.IsVisible = operation is not null || Status.IsVisible || Detail.IsVisible || OpenGameLog.IsVisible;
        if (reveal) RevealStartupHelp();
    }

    private void RevealStartupHelp()
    {
        if (!VerificationLinks.IsVisible && !MediaHelpLinks.IsVisible) return;
        Dispatcher.UIThread.Post(() => { if (!closed && (VerificationLinks.IsVisible || MediaHelpLinks.IsVisible)) Actions.BringIntoView(); }, DispatcherPriority.Loaded);
    }

    private void UpdateResponsiveLayout()
    {
        if (ContentGrid.Bounds.Width <= 0) return;
        var layout = ContentGrid.Bounds.Width < 360 ? 2 : ContentGrid.Bounds.Width < 560 ? 1 : 0;
        var stackedGraphics = layout != 0 || !DisplayPanel.IsVisible || !GraphicsPanel.IsVisible;
        Grid.SetColumn(GraphicsPanel, stackedGraphics ? 0 : 1);
        Grid.SetRow(GraphicsPanel, GraphicsPanel.IsVisible && stackedGraphics && DisplayPanel.IsVisible ? 1 : 0);
        SettingsPanel.ColumnDefinitions = new ColumnDefinitions(GraphicsPanel.IsVisible && !stackedGraphics ? "*,220" : "*");
        SettingsPanel.RowDefinitions = new RowDefinitions(GraphicsPanel.IsVisible && DisplayPanel.IsVisible && stackedGraphics ? "Auto,Auto" : "Auto");
        GraphicsPanel.Margin = !DisplayPanel.IsVisible ? default : stackedGraphics ? new Thickness(0, 8, 0, 0) : new Thickness(12, 0, 0, 0);
        if (headerLayout == layout) return;
        headerLayout = layout;
        var compact = layout != 0;
        Header.ColumnDefinitions = new ColumnDefinitions(compact ? "*,*,*" : "150,*,150");
        Header.RowDefinitions = new RowDefinitions(layout == 2 ? "78,Auto,Auto" : compact ? "78,Auto" : "78");
        Grid.SetColumn(Logo, compact ? 0 : 1); Grid.SetColumnSpan(Logo, compact ? 3 : 1);
        Grid.SetRow(WebsiteLinks, compact ? 1 : 0); Grid.SetColumnSpan(WebsiteLinks, layout == 2 ? 3 : compact ? 2 : 1);
        Grid.SetRow(SupportLinks, layout == 2 ? 2 : compact ? 1 : 0);
        Grid.SetColumn(SupportLinks, layout == 2 ? 0 : 2); Grid.SetColumnSpan(SupportLinks, layout == 2 ? 3 : 1);
        SupportLinks.Margin = layout == 2 ? new Thickness(0, 6, 0, 0) : default;
    }

    private void PaintUpdates(string? installedVersion)
    {
        var updates = new List<string>();
        if (launcherUpdate is { Available: true }) updates.Add("Launcher " + launcherUpdate.Version);
        if (installedVersion is not null && release is not null && (clientContentUpdate || Version.Parse(release.Version) > Version.Parse(installedVersion))) updates.Add("Client " + release.Version);
        if (addonRoot == Folder.Text && addonUpdate is { Available: true }) updates.Add("Addons " + addonUpdate.Version);
        Update.Background = (IBrush)Application.Current!.Resources[updates.Count > 0 ? "UpdateButton" : "RedButton"]!;
        ToolTip.SetTip(Update, updates.Count > 0 ? "Available: " + string.Join(" + ", updates) : addonCheckError ?? launcherCheckError ?? "Check GitHub for launcher, game and addon updates");
        Update.Content = updates.Count > 0 ? "Update ●" : "Update";
    }

    private void ShowReady()
    {
        RefreshActions();
        Status.Foreground = Brushes.White;
        var missing = rememberedFolder && InstallationPanel.IsVisible;
        var checkError = addonCheckError ?? launcherCheckError;
        var showCheckError = checkError is not null && (updateMessage is null || operation is null && !operationFailed);
        Status.Text = missing ? "Game folder not found" : showCheckError ? "Update check unavailable" : updateMessage ?? (Mode == "install" ? "Ready to install" : "");
        Detail.Text = missing ? "Locate the folder containing DungeonRunners.exe, or choose a new installation folder." : showCheckError ? checkError : updateDetail ?? "";
    }

    private async Task RunAsync(Func<CancellationToken, Task> action, bool closeOnSuccess = false, bool allowPreview = false)
    {
        if (operation is not null || conflict is not null || (preview && !allowPreview)) return;
        updateCheck?.Cancel();
        operation = new CancellationTokenSource();
        updateMessage = null; updateDetail = null; restartPending = false; operationFailed = false;
        applicationControlFailure = false;
        mediaFailure = null;
        var succeeded = false;
        committing = false;
        Cancel.IsVisible = true;
        Cancel.IsEnabled = true;
        Progress.IsVisible = true;
        TransferRow.IsVisible = true;
        Progress.IsIndeterminate = true;
        Transfer.Text = "";
        Status.Foreground = Brushes.White;
        RefreshActions();
        try { await action(operation.Token); succeeded = true; ShowReady(); }
        catch (ClientConflictException e) { ShowConflict(e, action, closeOnSuccess); }
        catch (OperationCanceledException)
        {
            operationFailed = true;
            Status.Text = updateMessage = operation.IsCancellationRequested ? "Cancelled" : "Connection timed out";
            Detail.Text = updateDetail = "Select Update to retry. Existing game files and settings are preserved.";
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or System.Security.SecurityException or HttpRequestException or InvalidOperationException or ArgumentException or System.Text.Json.JsonException or Win32Exception or KeyNotFoundException or System.Runtime.InteropServices.COMException)
        {
            operationFailed = true;
            var appControl = applicationControlFailure = ApplicationControlHelp.AppliesTo(e);
            mediaFailure = e as WindowsMediaException;
            Status.Text = updateMessage = appControl ? ApplicationControlHelp.Title : mediaFailure?.Title ?? "Could not finish";
            Status.Foreground = new SolidColorBrush(Color.FromRgb(245, 174, 140));
            Detail.Text = updateDetail = appControl ? ApplicationControlHelp.Text : e.Message;
        }
        finally
        {
            operation.Dispose();
            operation = null;
            committing = false;
            Cancel.IsVisible = false;
            Progress.IsVisible = false;
            TransferRow.IsVisible = false;
            Transfer.Text = "";
            RefreshGraphics(force: true);
            RefreshActions();
        }
        if (quitRequested || succeeded && (closeOnSuccess || restartPending)) Close();
    }

    private void ShowConflict(ClientConflictException error, Func<CancellationToken, Task> action, bool closeOnSuccess)
    {
        conflict = error; conflictAction = action; conflictClose = closeOnSuccess;
        ConflictDetail.Text = error.CanRestore
            ? "DungeonRunners.exe has changes in required code. Restore creates a backup and replaces only the conflicting parts. Other patches, settings and extra files are kept."
            : "The executable has an unsupported layout. Automatic restoration is unavailable. Keep your file and use a supported client version.";
        RestoreRequired.IsVisible = error.CanRestore;
        ConflictPanel.IsVisible = true;
        Status.Text = "Client conflict"; Detail.Text = "";
        RefreshActions();
        KeepChanges.Focus();
    }

    private void KeepChangesClick(object sender, RoutedEventArgs e)
    {
        conflict = null; conflictAction = null; ConflictPanel.IsVisible = false;
        Status.Text = "Cancelled"; Detail.Text = "Your client changes were kept.";
        RefreshActions();
    }

    private async void RestoreRequiredClick(object sender, RoutedEventArgs e)
    {
        var selected = conflict; var retry = conflictAction; var closeAfter = conflictClose;
        if (selected is null || retry is null || !selected.CanRestore) return;
        conflict = null; conflictAction = null; ConflictPanel.IsVisible = false;
        await RunAsync(async token =>
        {
            if (SafeFiles.Root(Folder.Text ?? "") != selected.Root) throw new IOException("The installation folder changed. Select Update again.");
            if (releaseBytes is null) await FetchAsync(token);
            var progress = new Progress<ProgressInfo>(p => { Status.Text = p.Phase; Detail.Text = p.Detail; if (p.Phase == "Installing") { committing = true; Cancel.IsEnabled = false; } });
            await Task.Run(() => installer.ApplyAsync(selected.Root, releaseBytes!, downloads.PackageAsync, progress, token, selected), token);
            await retry(token);
        }, closeAfter);
    }

    private async Task<InstallResult> InstallAsync(CancellationToken token, bool prepareMedia = false)
    {
        if (releaseBytes is null) await FetchAsync(token);
        var root = SafeFiles.Root(Folder.Text ?? "");
        var initializeArmCompatibility = !File.Exists(SafeFiles.Under(root, "DungeonRunners.exe")) && installer.InstalledManifest(root) is null;
        var createShortcut = Mode == "install" && DesktopShortcut.IsChecked == true;
        var progress = new Progress<ProgressInfo>(p =>
        {
            Status.Text = p.Phase;
            Detail.Text = p.Detail;
            if (p.Phase == "Installing")
            {
                committing = true;
                Cancel.IsEnabled = false;
            }
            Progress.IsIndeterminate = p.Total <= 0;
            Progress.Value = p.Total > 0 ? p.Completed * 100.0 / p.Total : 0;
            Transfer.Text = p.Total > 0 ? $"{p.Completed / 1048576.0:F1} / {p.Total / 1048576.0:F1} MiB" : "";
        });
        var result = await Task.Run(() => installer.ApplyAsync(root, releaseBytes!, downloads.PackageAsync, progress, token), token);
        InstallationLocation.Save(root); rememberedFolder = true;
        await InstallEntryPointsAsync(root, createShortcut, installer.InstalledManifest(root)?.Schema == 2);
        var requirements = await EnsureRequirementsAsync(root, token, initializeArmCompatibility, prepareMedia);
        return result with { RequirementsChanged = requirements.Changed };
    }

    private async Task<RuntimeSetup> EnsureRequirementsAsync(string root, CancellationToken token, bool initializeArmCompatibility = false, bool prepareMedia = false)
    {
        committing = false;
        Cancel.IsEnabled = true;
        Transfer.Text = "";
        var progress = new Progress<ProgressInfo>(p =>
        {
            Status.Text = p.Phase;
            Detail.Text = p.Detail;
            Progress.IsIndeterminate = p.Total <= 0;
            if (p.Total > 0) Progress.Value = p.Completed * 100.0 / p.Total;
            Transfer.Text = p.Total > 0 ? $"{p.Completed / 1048576.0:F1} / {p.Total / 1048576.0:F1} MiB" : "";
        });
        void Commit() => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; });
        return await Task.Run(async () =>
        {
            var requirements = await Dependencies.EnsureAsync(root, downloads, progress, Commit, token, initializeArmCompatibility: initializeArmCompatibility);
            if (prepareMedia) await windowsMedia.EnsureAsync(progress, () => { EnsureClosed(root); Commit(); }, token);
            var graphicsChanged = OperatingSystem.IsWindows() && await new GraphicsBackend(EnsureClosed).EnsureAsync(root, downloads, progress, token, Commit);
            return requirements with { Changed = requirements.Changed || graphicsChanged };
        }, token);
    }

    private static async Task InstallEntryPointsAsync(string root, bool createShortcut, bool retirePreviousEntries = false)
    {
        var source = LauncherExecutable.Path;
        if (System.Reflection.Assembly.GetEntryAssembly()?.GetName().Name == "DungeonRunnersLauncher")
        {
            EnsureClosed(root);
            using var installLock = Installer.Lock(root);
            var launcher = await Shortcuts.InstallLauncherAsync(root, source, retirePreviousEntries);
            if (createShortcut)
            {
                var desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory, Environment.SpecialFolderOption.DoNotVerify);
                if (string.IsNullOrEmpty(desktop)) desktop = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Desktop");
                Shortcuts.Create(launcher, root, desktop);
            }
        }
    }

    private async void PrimaryClick(object sender, RoutedEventArgs e)
    {
        var mode = Mode;
        await RunAsync(async token =>
        {
            if (mode != "play") { await InstallAsync(token, prepareMedia: true); return; }
            var root = SafeFiles.Root(Folder.Text ?? "");
            ClientCompatibility.Require(root, ClientCompatibility.Read(SafeFiles.Under(root, "DungeonRunners.exe")), ClientCompatibility.Installed);
            var requirements = await EnsureRequirementsAsync(root, token, prepareMedia: true);
            var cachedRelease = releaseBytes;
            Task<byte[]> AcquireManifest(CancellationToken ct) => cachedRelease is not null
                ? Task.FromResult(cachedRelease) : downloads.ReadManifestAsync(ct);
            Status.Text = "Starting game";
            Detail.Text = "Checking the client and connection settings…";
            if (!IsRunning(root)) await InstallEntryPointsAsync(root, false);
            InstallationLocation.Save(root); rememberedFolder = true;
            var monitor = GameDisplay.Resolve(monitorSelection, GameMonitors());
            if (monitorSelection.Length > 0 && monitor is null) throw new IOException("The selected game monitor is unavailable. Choose Use game settings or reconnect the monitor.");
            if (requirements.Wine is not null)
            {
                await Task.Run(() => installer.PreparePlayAsync(root, AcquireManifest, token), token);
                LinuxGameDisplay.Snapshot? before = null;
                if (OperatingSystem.IsLinux() && monitor is not null)
                {
                    var progress = new Progress<ProgressInfo>(value => { Status.Text = value.Phase; Detail.Text = value.Detail; });
                    await Dependencies.EnsureMonitorToolAsync(progress, () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; }), token);
                    before = await LinuxGameDisplay.CaptureAsync(token);
                }
                await Task.Run(() => GameDisplay.Prepare(root, monitor, token), token);
                token.ThrowIfCancellationRequested();
                committing = true; Cancel.IsEnabled = false;
                try
                {
                    var session = await GameSession.StartAsync(root, requirements.Wine, x11Monitor: OperatingSystem.IsLinux() && monitor is not null);
                    if (OperatingSystem.IsLinux() && monitor is not null && before is not null) await LinuxGameDisplay.PlaceAsync(session, root, monitor, before, token);
                }
                finally { OpenGameLog.IsVisible = GameSession.LatestLog(root) is not null; }
                return;
            }
            Process? process = null;
            try
            {
                await Task.Run(() => GameDisplay.Prepare(root, monitor, token), token);
                await Task.Run(() => installer.PreparePlayAsync(root, AcquireManifest, token, game =>
                {
                    process = Process.Start(GameLaunch.Command(game, requirements.Wine)) ?? throw new IOException("The game could not be started.");
                }), token);
                if (OperatingSystem.IsWindows() && monitor is not null) await WindowsGameDisplay.PlaceAsync(process!, root, monitor, token);
                await GameTaskbar.ConfigureAsync(process!, root);
            }
            finally { process?.Dispose(); }
        });
    }

    private void OpenGameLogClick(object sender, RoutedEventArgs e)
    {
        try
        {
            if (GameSession.LatestLog(SafeFiles.Root(Folder.Text ?? "")) is { } path)
                using (Process.Start(new ProcessStartInfo(path) { UseShellExecute = true })) { }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or Win32Exception)
        {
            Detail.Text = error.Message;
        }
    }

    private async void UpdateClick(object sender, RoutedEventArgs e) => await RunAsync(async token =>
    {
        await FetchAsync(token);
        var result = await InstallAsync(token);
        await CheckAddonsAsync(token);
        var addonsChanged = addonUpdate is { Available: true };
        if (addonsChanged) await UpdateAddonsAsync(token);
        if (addonsChanged && (addonCheckError is not null || addonUpdate is not { Available: false }))
            throw new IOException(addonCheckError ?? "Addon verification did not finish. Select Addons to retry.");
        await CheckLauncherAsync(token);
        if (launcherUpdate is { Available: true } update)
        {
            committing = false; Cancel.IsEnabled = true;
            var root = SafeFiles.Root(Folder.Text!);
            var progress = new Progress<ProgressInfo>(p => { Status.Text = "Updating launcher"; Detail.Text = p.Detail; Progress.IsIndeterminate = p.Total <= 0; Progress.Value = p.Total > 0 ? p.Completed * 100.0 / p.Total : 0; });
            var file = await downloads.VerifiedFileAsync(update.Asset, SafeFiles.Under(root, ".dr-client/cache"), progress, token, LauncherUpdates.ValidateUrl);
            var plan = await LauncherReplacement.PrepareAsync(root, file, update.Asset.Sha256, token);
            token.ThrowIfCancellationRequested();
            committing = true; Cancel.IsEnabled = false;
            await LauncherReplacement.StartAsync(plan, CancellationToken.None);
            restartPending = true;
            updateMessage = "Restarting launcher";
            return;
        }
        SetUpdateResult(result.ChangedFiles > 0 || result.RequirementsChanged || addonsChanged, addonUpdate is not null);
    });

    private void SetUpdateResult(bool changed, bool addonsInstalled)
    {
        var checkErrors = new[] { addonCheckError, launcherCheckError }.OfType<string>().ToArray();
        if (checkErrors.Length != 0)
        {
            updateMessage = changed ? "Updates installed" : "Update check incomplete";
            updateDetail = string.Join(" ", checkErrors);
            return;
        }
        updateMessage = changed ? "Updates installed" : "Everything is up to date";
        updateDetail = addonsInstalled ? "Launcher, game and addons checked on GitHub." : "Launcher and game checked on GitHub. Addons are not installed.";
    }
    private async void RepairClick(object sender, RoutedEventArgs e) => await RunAsync(async token =>
    {
        if (releaseBytes is null)
        {
            try { await FetchAsync(token); }
            catch (HttpRequestException) { releaseBytes = LocalManifest(); }
        }
        await InstallAsync(token);
    });

    private async void BrowseClick(object sender, RoutedEventArgs e)
    {
        try
        {
            var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
            {
                Title = "Choose the Dungeon Runners folder", AllowMultiple = false,
                SuggestedStartLocation = Directory.Exists(Folder.Text) ? await StorageProvider.TryGetFolderFromPathAsync(Folder.Text!) : null
            });
            if (folders.Count == 1 && folders[0].TryGetLocalPath() is { } path) Folder.Text = path;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidOperationException or NotSupportedException or Win32Exception)
        {
            Detail.Text = "The folder picker is unavailable. Enter the installation path above.";
        }
    }

    private void FolderChanged(object? sender, TextChangedEventArgs e)
    {
        updateCheck?.Cancel();
        addonUpdate = null; addonRoot = null; addonCheckError = null;
        updateMessage = null; updateDetail = null;
        RefreshActions();
        if (ready && operation is null) ShowReady();
    }
    private void AddonsClick(object sender, RoutedEventArgs e)
    {
        AddonsPanel.IsVisible = !AddonsPanel.IsVisible;
        if (AddonsPanel.IsVisible) AddonScroll.Offset = default;
    }
    private void CloseAddonsClick(object sender, RoutedEventArgs e) => AddonsPanel.IsVisible = false;
    private void BuildAddonList()
    {
        foreach (var addon in AddonCatalog.All)
        {
            var state = new TextBlock { FontSize = 11, Foreground = Brushes.Tan, TextWrapping = TextWrapping.Wrap };
            var install = new Button { Content = "Install", Tag = addon.Id, FontSize = 12, Width = 90, MinHeight = 30, Padding = new Thickness(8, 2) };
            var uninstall = new Button { Content = "Uninstall", Tag = addon.Id, FontSize = 12, Width = 90, MinHeight = 30, Padding = new Thickness(8, 2) };
            install.Click += async (_, _) => await ChangeAddonAsync(addon.Id, true);
            uninstall.Click += async (_, _) => await ChangeAddonAsync(addon.Id, false);
            var buttons = new StackPanel { VerticalAlignment = Avalonia.Layout.VerticalAlignment.Center, HorizontalAlignment = Avalonia.Layout.HorizontalAlignment.Right, Spacing = 4 }; buttons.Children.Add(install); buttons.Children.Add(uninstall);
            var text = new StackPanel { Spacing = 4 };
            text.Children.Add(new TextBlock { Text = addon.Name, FontSize = 14, Foreground = Brushes.Tan, TextWrapping = TextWrapping.Wrap });
            text.Children.Add(new TextBlock { Text = addon.Description, FontSize = 12, TextWrapping = TextWrapping.Wrap });
            text.Children.Add(state);
            var content = new Grid(); content.Children.Add(text); content.Children.Add(buttons);
            AddonList.Children.Add(new Border { Tag = addon.Id, BorderBrush = new SolidColorBrush(Color.Parse("#57422D")), BorderThickness = new Thickness(0, 0, 0, 1), Padding = new Thickness(0, 10), Child = content });
            addonRows.Add(addon.Id, new(state, install, uninstall, content, buttons));
        }
        UpdateAddonLayout();
    }

    private void UpdateAddonLayout()
    {
        var compact = AddonsPanel.Bounds.Width < 380;
        AddonHeader.RowDefinitions = new RowDefinitions(compact ? "Auto,Auto" : "Auto");
        Grid.SetColumnSpan(AddonTitle, compact ? 2 : 1);
        Grid.SetRow(CloseAddons, compact ? 1 : 0);
        AddonTitle.Margin = compact ? new Thickness(0, 0, 0, 6) : new Thickness(0, 0, 12, 0);
        foreach (var row in addonRows.Values)
        {
            row.Layout.ColumnDefinitions = new ColumnDefinitions(compact ? "*" : "*,Auto");
            row.Layout.RowDefinitions = new RowDefinitions(compact ? "Auto,Auto" : "Auto");
            Grid.SetColumn(row.Actions, compact ? 0 : 1);
            Grid.SetRow(row.Actions, compact ? 1 : 0);
            row.Actions.Margin = compact ? new Thickness(0, 8, 0, 0) : new Thickness(14, 0, 0, 0);
        }
    }

    private Task ChangeAddonAsync(string id, bool install) => RunAsync(async token =>
    {
        var addon = AddonCatalog.Find(id);
        var root = SafeFiles.Root(Folder.Text ?? "");
        if (gameRunning()) throw new IOException("Close Dungeon Runners before changing addons.");
        if (addonAction is not null) await addonAction(id, install, token);
        else
        {
            var progress = new Progress<ProgressInfo>(p => { Status.Text = p.Phase; Detail.Text = p.Detail; });
            Action committing = () => Dispatcher.UIThread.Invoke(() => { this.committing = true; Cancel.IsEnabled = false; });
            var manager = new AndroidAddons(EnsureClosed);
            if (install)
            {
                var selected = AddonCatalog.ActiveIds(root).Append(id).Distinct(StringComparer.Ordinal).ToArray();
                await Task.Run(() => manager.InstallAsync(root, downloads, progress, token, selected, committing), token);
            }
            else await Task.Run(() => manager.RemoveAsync(root, id, token, progress, committing), token);
        }
        addonUpdate = null; addonCheckError = null; addonRoot = null;
        updateMessage = addon.Name + (install ? " installed" : " uninstalled");
        updateDetail = "Settings and history were kept.";
    }, allowPreview: addonAction is not null);

    private async void InstallAddonsClick(object sender, RoutedEventArgs e) => await RunAsync(async token =>
    {
        var root = SafeFiles.Root(Folder.Text ?? "");
        var progress = new Progress<ProgressInfo>(p => { Status.Text = p.Phase; Detail.Text = p.Detail; });
        await Task.Run(() => new AndroidAddons(EnsureClosed).InstallAsync(root, downloads, progress, token, AddonCatalog.All.Select(a => a.Id).ToArray(),
            () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; })), token);
        await CheckAddonsAsync(token);
        if (addonCheckError is not null || addonUpdate is not { Available: false }) throw new IOException(addonCheckError ?? "Addon verification did not finish. Select Addons to retry.");
        SetAddonResult(addonUpdate.Version);
    });

    private void SetAddonResult(string version)
    {
        updateMessage = "Addons installed";
        updateDetail = "Latest GitHub release: " + version;
    }

    private async void UninstallAddonsClick(object sender, RoutedEventArgs e) => await RunAsync(async token =>
    {
        var root = SafeFiles.Root(Folder.Text ?? "");
        var progress = new Progress<ProgressInfo>(p => { Status.Text = p.Phase; Detail.Text = p.Detail; });
        await Task.Run(() => new AddonRemoval(EnsureClosed).RunAsync(root, downloads,
            () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; }), progress, token), token);
        addonRoot = Folder.Text; addonUpdate = null; addonCheckError = null;
        updateMessage = "Addons uninstalled";
        updateDetail = "Game files, settings and history were kept. Select Install addons to use them again.";
    });

    private async Task UpdateAddonsAsync(CancellationToken token)
    {
        var root = SafeFiles.Root(Folder.Text ?? "");
        var progress = new Progress<ProgressInfo>(p => { Status.Text = p.Phase; Detail.Text = p.Detail; });
        if (!AddonCatalog.HasSelection(root)) await Task.Run(() => Dependencies.EnsureAddonToolsAsync(progress, () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; }), token), token);
        var message = await Task.Run(() => AddonBridge.RunAsync(root, downloads, EnsureClosed, () => Dispatcher.UIThread.Invoke(() => { committing = true; Cancel.IsEnabled = false; }), progress, token), token);
        InstallationLocation.Save(root); rememberedFolder = true;
        Status.Text = "Addons ready";
        Detail.Text = message;
        ToolTip.SetTip(Detail, message);
        await CheckAddonsAsync(token);
    }
    private void CancelClick(object sender, RoutedEventArgs e) { if (!committing) operation?.Cancel(); }
    private void WebsiteClick(object sender, RoutedEventArgs e) => OpenWebsite("https://www.dungeonrunnersreborn.com/");
    private void ArmoryClick(object sender, RoutedEventArgs e) => OpenWebsite("https://dr-armory.com/");
    private void LeaderboardClick(object sender, RoutedEventArgs e) => OpenWebsite("https://play.dungeonrunnersreborn.com/");
    private void DiscordClick(object sender, RoutedEventArgs e) => OpenWebsite("https://discord.gg/hpXWhuS9Yj");
    private void VerifyRepositoryClick(object sender, RoutedEventArgs e) => OpenWebsite(ApplicationControlHelp.RepositoryUrl);
    private void VerifyCommunityClick(object sender, RoutedEventArgs e) => OpenWebsite(ApplicationControlHelp.CommunityUrl);
    private void MediaHelpClick(object sender, RoutedEventArgs e) { if (mediaFailure is { } failure) OpenWebsite(failure.HelpUrl); }
    private void DesyncReportClick(object sender, RoutedEventArgs e) => OpenWebsite("https://play.dungeonrunnersreborn.com/report-desync");
    private void OpenWebsite(string url)
    {
        try { openUrl(url); }
        catch (Exception error) when (error is InvalidOperationException or Win32Exception)
        {
            Detail.Text = "Could not open the browser. Visit " + url;
        }
    }

    private static bool IsRunning(string root) => GameLaunch.IsRunning();

    private static void EnsureClosed(string root)
    {
        if (IsRunning(root)) throw new IOException("Close Dungeon Runners before changing this installation.");
    }

    private void QuitClick(object sender, RoutedEventArgs e)
    {
        quitRequested = true;
        Quit.IsEnabled = false;
        Close();
    }

    private void OnClosing(object? sender, WindowClosingEventArgs e)
    {
        if (quitRequested || operation is null) ToolTip.SetServiceEnabled(this, false);
        foreach (var control in this.GetVisualDescendants().OfType<Control>().ToArray()) ToolTip.SetIsOpen(control, false);
        if (operation is not null)
        {
            e.Cancel = true;
            if (!committing)
            {
                operation.Cancel();
                Detail.Text = quitRequested ? "Cancelling safely before closing…" : "Cancelling safely. You can close the launcher when this finishes.";
            }
            else if (quitRequested) Detail.Text = "Finishing the update before closing…";
            return;
        }
        timer.Stop();
        Screens.Changed -= MonitorsChanged;
        closed = true;
        updateCheck?.Cancel();
        artworkTimer.Stop();
        updateTimer.Stop();
        downloads.Dispose();
        if (ArtworkBack.Source != ArtworkImage.Source) (ArtworkBack.Source as IDisposable)?.Dispose();
        (ArtworkImage.Source as IDisposable)?.Dispose();
        ArtworkBack.Source = null;
        ArtworkImage.Source = null;
    }
}
