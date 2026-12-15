using Avalonia;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Media;
using DungeonRunners.Client;

namespace DungeonRunners.Launcher;

public partial class MainWindow
{
    private sealed record AddonRow(TextBlock State, Button Install, Button Uninstall, Grid Layout, StackPanel Actions);
    private readonly Dictionary<string, AddonRow> addonRows = new();
    private bool? compactAddons;

    private void RefreshAddonRows(bool busy, bool installed, bool running, bool removalPending)
    {
        var selected = installation?.Addons ?? Array.Empty<string>();
        var canChangeAddon = !running && installed && !removalPending;
        foreach (var addon in AddonCatalog.All)
        {
            var present = selected.Contains(addon.Id);
            var row = addonRows[addon.Id];
            row.State.Text = present ? "Installed" : "Not installed";
            row.Install.IsVisible = !present;
            row.Uninstall.IsVisible = present;
            SetActionAvailability(row.Install, canChangeAddon, busy);
            SetActionAvailability(row.Uninstall, canChangeAddon, busy);
        }
        InstallAddons.IsVisible = selected.Count < AddonCatalog.All.Count && !removalPending;
        SetActionAvailability(InstallAddons, canChangeAddon, busy);
        UninstallAddons.IsVisible = installation?.HasRuntime == true || removalPending;
        SetActionAvailability(UninstallAddons, !running && UninstallAddons.IsVisible, busy);
        AddonNotice.IsVisible = running;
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
            Button ActionButton(string label, bool install)
            {
                var button = new Button { Content = label, Tag = addon.Id, FontSize = 12, Width = 90, MinHeight = 30, Padding = new Thickness(8, 2) };
                button.Click += async (_, _) => await ChangeAddonAsync(addon.Id, install);
                return button;
            }
            var state = new TextBlock { FontSize = 11, Foreground = Brushes.Tan, TextWrapping = TextWrapping.Wrap };
            var install = ActionButton("Install", true);
            var uninstall = ActionButton("Uninstall", false);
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
        if (compactAddons == compact) return;
        compactAddons = compact;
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
            var progress = CreateProgress();
            var manager = new AndroidAddons(EnsureClosed);
            if (install)
            {
                var selected = AddonCatalog.ActiveIds(root).Append(id).Distinct(StringComparer.Ordinal).ToArray();
                await Task.Run(() => manager.InstallAsync(root, downloads, progress, token, selected, Commit), token);
            }
            else await Task.Run(() => manager.RemoveAsync(root, id, token, progress, Commit), token);
        }
        addonUpdate = null; addonCheckError = null; addonRoot = null;
        updateMessage = addon.Name + (install ? " installed" : " uninstalled");
        updateDetail = "Settings and history were kept.";
    }, allowPreview: addonAction is not null);

    private async void InstallAddonsClick(object sender, RoutedEventArgs e) => await RunAsync(async token =>
    {
        var root = SafeFiles.Root(Folder.Text ?? "");
        var progress = CreateProgress();
        await Task.Run(() => new AndroidAddons(EnsureClosed).InstallAsync(root, downloads, progress, token, AddonCatalog.All.Select(a => a.Id).ToArray(),
            Commit), token);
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
        var progress = CreateProgress();
        await Task.Run(() => new AddonRemoval(EnsureClosed).RunAsync(root, downloads,
            Commit, progress, token), token);
        addonRoot = Folder.Text; addonUpdate = null; addonCheckError = null;
        updateMessage = "Addons uninstalled";
        updateDetail = "Game files, settings and history were kept. Select Install addons to use them again.";
    });

    private async Task UpdateAddonsAsync(CancellationToken token)
    {
        var root = SafeFiles.Root(Folder.Text ?? "");
        var progress = CreateProgress();
        if (!AddonCatalog.HasSelection(root)) await Task.Run(() => Dependencies.EnsureAddonToolsAsync(progress, Commit, token), token);
        var message = await Task.Run(() => AddonBridge.RunAsync(root, downloads, EnsureClosed, Commit, progress, token), token);
        InstallationLocation.Save(root); rememberedFolder = true;
        Status.Text = "Addons ready";
        Detail.Text = message;
        ToolTip.SetTip(Detail, message);
        await CheckAddonsAsync(token);
    }
}
