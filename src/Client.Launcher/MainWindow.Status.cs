using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using DungeonRunners.Client;

namespace DungeonRunners.Launcher;

public partial class MainWindow
{
    private InstallationStatus? installation;
    private Task scanning = Task.CompletedTask;
    private int scanRevision;
    private bool monitorsAvailable;

    private static void SetActionAvailability(Button button, bool available, bool busy)
    {
        button.Classes.Set("operation-locked", available && busy);
        button.IsEnabled = available && !busy;
    }

    private Task RefreshInstallationAsync(bool invalidate = false)
    {
        if (!ready || closed) return Task.CompletedTask;
        if (invalidate) scanRevision++;
        if (scanning.IsCompleted) scanning = ScanAsync();
        return scanning;
    }

    private async Task ScanAsync()
    {
        // Coalesce timer ticks. A folder change or a completed write invalidates in-flight results.
        while (!closed)
        {
            var revision = scanRevision;
            var folder = Folder.Text ?? "";
            var previous = installation;
            var result = await Task.Run(() => InstallationStatus.Read(folder, ReleaseKey.PublicKey, gameRunning, previous));
            if (closed) return;
            if (revision != scanRevision || folder != (Folder.Text ?? "")) continue;
            if (result.SameDisplayAs(previous)) return;
            installation = result;
            RefreshActions();
            return;
        }
    }

    private void RefreshActions()
    {
        if (!ready) return;
        var busy = operation is not null || conflict is not null;
        var installed = installation?.Installed == true;
        var gamePresent = installation?.GamePresent == true;
        var running = installation?.Running == true;
        var removalPending = installation?.RemovalPending == true;
        OpenGameLog.IsVisible = installation?.HasLog == true;
        var installedManifest = installation?.Manifest;
        clientContentUpdate = installedManifest is not null && release is not null && !Installer.SameContent(installedManifest, release);
        Mode = installed ? "play" : "install";
        PaintUpdates(installedManifest?.Version);
        Primary.Content = Mode == "play" ? "Play" : "Install game";
        SetActionAvailability(Primary, installed || installation is not null && !running && (releaseBytes is not null || preview), busy);
        SetActionAvailability(Update, installation is not null && !running, busy);
        SetActionAvailability(Repair, !running && gamePresent, busy);
        SetActionAvailability(Addons, true, busy);
        RefreshAddonRows(busy, installed, running, removalPending);
        DesktopShortcut.IsEnabled = !busy;
        DesktopShortcut.IsVisible = Mode == "install";
        InstallationPanel.IsVisible = !gamePresent;
        Folder.IsEnabled = !busy;
        SetActionAvailability(Browse, true, busy);
        GameMonitor.IsEnabled = !busy && monitorsAvailable;
        RefreshGraphics(running: running);
        GraphicsMode.IsEnabled = GraphicsBackend.SupportsSelection && installation is not null && !busy && !running && graphicsError is null;
        RefreshStatusVisibility();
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

    private async void FolderChanged(object? sender, TextChangedEventArgs e)
    {
        updateCheck?.Cancel();
        addonUpdate = null; addonRoot = null; addonCheckError = null;
        updateMessage = null; updateDetail = null;
        if (!ready) return;
        installation = null;
        RefreshActions();
        await RefreshInstallationAsync(invalidate: true);
        if (!closed && operation is null) ShowReady();
    }
}
