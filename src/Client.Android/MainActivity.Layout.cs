using global::Android.Content;
using global::Android.Graphics;
using global::Android.Graphics.Drawables;
using global::Android.Views;
using global::Android.Widget;
using DungeonRunners.Client;

namespace DungeonRunners.Android;

public sealed partial class MainActivity
{
    private LinearLayout body = null!;
    private ScrollView scroll = null!;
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
    private Button diagnostics = null!;
    private Typeface? font;
    private Bitmap? artBitmap;
    private readonly Color gold = Color.Rgb(235, 195, 108);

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
        var view = new Button(this) { Text = label, TextSize = 15, Typeface = font, Background = Frame(true), Gravity = GravityFlags.Center };
        view.SetAllCaps(false);
        view.SetTextColor(gold);
        view.SetMinWidth(0);
        view.SetMinimumWidth(0);
        view.SetMinHeight(Dp(48));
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
        scroll = new ScrollView(this) { FillViewport = true };
        body = new LinearLayout(this) { Orientation = Orientation.Vertical };
        body.SetGravity(GravityFlags.Center);
        scroll.AddView(body, new ScrollView.LayoutParams(-1, -2));
        screen.AddView(scroll, new FrameLayout.LayoutParams(-1, -1));
        banner = new LinearLayout(this) { Orientation = Orientation.Vertical };
        panel = new LinearLayout(this) { Orientation = Orientation.Vertical, Background = Frame() };
        panel.SetGravity(GravityFlags.CenterVertical);
        panel.SetPadding(Dp(14), Dp(12), Dp(14), Dp(14));
        body.AddView(banner);
        body.AddView(panel);
        links = new LinearLayout(this);
        foreach (var link in new[] { ("Website", "https://play.dungeonrunnersreborn.com/"), ("Armory", "https://dr-armory.com/"), ("Discord", "https://discord.gg/hpXWhuS9Yj") })
            links.AddView(Button(link.Item1, () => { OpenUrl(link.Item2); return Task.CompletedTask; }), ButtonSlot(links));
        logo = new ImageView(this);
        using (var stream = Assets.Open("Art/AdFrame_DRLogo.png")) logo.SetImageDrawable(Drawable.CreateFromStream(stream, null));
        logo.SetScaleType(ImageView.ScaleType.FitCenter);
        banner.AddView(logo);
        artwork = new ImageView(this) { Background = Frame() };
        artwork.SetAdjustViewBounds(true);
        artwork.SetPadding(Dp(1), Dp(1), Dp(1), Dp(1));
        artwork.SetScaleType(ImageView.ScaleType.FitCenter);
        banner.AddView(artwork);
        banner.AddView(links, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(10) });
        path = Text("Download / Dungeon Runners", 13);
        path.ContentDescription = root;
        path.Visibility = ViewStates.Gone;
        panel.AddView(path);
        status = Text("Dungeon Runners", 22);
        detail = Text("Checking installation…", 15);
        detail.SetTextColor(Color.Rgb(249, 235, 206));
        detail.SetMinLines(2);
        panel.AddView(status, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(3) });
        panel.AddView(detail, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(3), BottomMargin = Dp(4) });
        progress = new ProgressBar(this, null, global::Android.Resource.Attribute.ProgressBarStyleHorizontal) { Max = 100, Visibility = ViewStates.Invisible };
        progress.ProgressTintList = global::Android.Content.Res.ColorStateList.ValueOf(gold);
        panel.AddView(progress, new LinearLayout.LayoutParams(-1, Dp(6)));
        actions = new LinearLayout(this);
        primary = Button("Install", Primary);
        update = Button("Update", () => Run(UpdateAll, requiresStorage: installed));
        foreach (var button in new[] { primary, update }) actions.AddView(button, ButtonSlot(actions));
        panel.AddView(actions, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(8) });
        cancel = Button("Cancel", ConfirmCancel);
        cancel.Visibility = ViewStates.Gone;
        panel.AddView(cancel, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(8) });
        diagnostics = Button("Diagnostics", () =>
        {
            StartActivity(new Intent().SetComponent(new ComponentName(PackageName!, "com.termux.x11.RuntimeReportActivity")));
            return Task.CompletedTask;
        });
        panel.AddView(diagnostics, new LinearLayout.LayoutParams(-1, -2) { TopMargin = Dp(8) });
        scroll.LayoutChange += (_, e) =>
        {
            if (e.Right - e.Left != e.OldRight - e.OldLeft || e.Bottom - e.Top != e.OldBottom - e.OldTop)
                scroll.Post(FitLayout);
        };
        SetContentView(screen);
        FitLayout();
    }

    private LinearLayout.LayoutParams ButtonSlot(LinearLayout row) =>
        new(0, -2, 1) { MarginStart = row.ChildCount == 0 ? 0 : Dp(8) };

    public override void OnConfigurationChanged(global::Android.Content.Res.Configuration configuration)
    {
        base.OnConfigurationChanged(configuration);
        if (body is not null) FitLayout();
    }

    private void FitLayout()
    {
        // Use the available viewport, including when a foldable or a desktop window changes size.
        if (destroyed) return;
        var metrics = Resources!.DisplayMetrics!;
        var width = scroll.Width > 0 ? scroll.Width - scroll.PaddingLeft - scroll.PaddingRight : metrics.WidthPixels;
        var height = scroll.Height > 0 ? scroll.Height - scroll.PaddingTop - scroll.PaddingBottom : metrics.HeightPixels;
        if (width <= 0 || height <= 0) return;
        var wide = width >= Dp(600) && (width >= height * 1.55 || height < Dp(500));
        var gap = Dp(wide ? 20 : 12);
        var inset = Math.Min(width / 10, Dp(width < Dp(370) ? 12 : 24));
        var column = Math.Min(Dp(wide ? 474 : 548), wide ? (width - inset * 2 - gap) / 2 : width - inset * 2);
        var logoHeight = Dp(wide ? 54 : height < Dp(560) ? 56 : 76);
        // Keep both rows of actions in view. Larger accessibility text can expand the scroll area.
        var bannerChrome = logoHeight + Dp(68);
        var available = height - bannerChrome - Dp(wide ? 20 : 292);
        var imageHeight = Math.Min((int)(column * .53515625), Math.Max(Dp(96), available));
        var imageWidth = Math.Min(column, (int)Math.Round(imageHeight / .53515625));
        if (!wide) column = Math.Min(column, Math.Max(Dp(336), imageWidth));
        body.Orientation = wide ? Orientation.Horizontal : Orientation.Vertical;
        body.SetPadding(inset, Dp(10), inset, Dp(10));
        panel.SetMinimumHeight(wide ? bannerChrome + imageHeight : 0);
        banner.LayoutParameters = new LinearLayout.LayoutParams(column, -2);
        panel.LayoutParameters = new LinearLayout.LayoutParams(column, -2) { MarginStart = wide ? gap : 0, TopMargin = wide ? 0 : gap };
        logo.LayoutParameters = new LinearLayout.LayoutParams(-1, logoHeight) { BottomMargin = Dp(10) };
        artwork.LayoutParameters = new LinearLayout.LayoutParams(imageWidth, imageHeight) { Gravity = GravityFlags.CenterHorizontal };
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
}
