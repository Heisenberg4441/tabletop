using Microsoft.UI;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using System.Text.Json.Nodes;
using Windows.Graphics;
using Windows.UI;

namespace Tabletop;

public sealed partial class MainWindow : Window
{
    private EngineClient? engine;
    private EngineClient Engine => engine ??= new EngineClient();
    private Grid RootGrid { get; } = new();
    private Grid content = new();
    private TextBlock status = new();
    private bool busy;
    private bool closed;
    private int generation;
    private string? current;
    private JsonObject? state;
    private readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(450) };

    public MainWindow()
    {
        Content = RootGrid;
        Title = "Tabletop";
        SystemBackdrop = new MicaBackdrop();
        AppWindow.Resize(new SizeInt32(1280, 840));
        timer.Tick += BotTick;
        Closed += (_, _) => { closed = true; StopPlay(); engine?.Dispose(); };
        ShowLibrary();
    }

    private void StopPlay()
    {
        generation++;
        busy = false;
        timer.Stop();
        poolAnimation.Stop();
        replayTracks = null;
        poolCanvas = null;
        poolBallViews.Clear();
    }

    private void ShowLibrary()
    {
        StopPlay(); current = null; state = null;
        var root = PageShell(null, out _);
        var scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
        var page = new StackPanel { Spacing = 24, Margin = new Thickness(32), MaxWidth = 1280 };
        page.Children.Add(new TextBlock { Text = "Game library", FontSize = 32, FontWeight = FontWeights.SemiBold });
        var grid = new Grid { ColumnSpacing = 18, RowSpacing = 18 };
        var games = new (string id, string subtitle)[]
        {
            ("pool", "Eight-ball, nine-ball and practice"),
            ("poker", "No-limit Texas Hold’em"),
            ("blackjack", "Beat the dealer to twenty-one"),
            ("durak", "Throw-ins and transfers"),
            ("solitaire", "Klondike, draw one or three"),
        };
        foreach (var game in games)
        {
            var tile = new Button
            {
                Padding = new Thickness(0), CornerRadius = new CornerRadius(8),
                HorizontalAlignment = HorizontalAlignment.Stretch, VerticalAlignment = VerticalAlignment.Stretch,
                HorizontalContentAlignment = HorizontalAlignment.Stretch, VerticalContentAlignment = VerticalAlignment.Top,
            };
            var panel = new StackPanel();
            var path = Path.Combine(AppContext.BaseDirectory, "covers", game.id + ".png");
            panel.Children.Add(new Image { Source = new BitmapImage(new Uri(path)), Stretch = Stretch.Uniform });
            var copy = new StackPanel { Spacing = 5, Margin = new Thickness(16) };
            copy.Children.Add(new TextBlock { Text = GameTitle(game.id), FontSize = 20, FontWeight = FontWeights.SemiBold });
            copy.Children.Add(new TextBlock { Text = game.subtitle, Opacity = 0.8, TextWrapping = TextWrapping.Wrap });
            panel.Children.Add(copy);
            tile.Content = panel;
            tile.Click += async (_, _) => await ShowGame(game.id);
            grid.Children.Add(tile);
        }
        void Reflow(double width)
        {
            int columns = Math.Clamp((int)(width / 330), 1, 3);
            if (columns == grid.ColumnDefinitions.Count) return;
            grid.ColumnDefinitions.Clear();
            grid.RowDefinitions.Clear();
            for (int i = 0; i < columns; i++) grid.ColumnDefinitions.Add(new ColumnDefinition());
            for (int i = 0; i < games.Length; i++)
            {
                if (i % columns == 0) grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                var tile = (Button)grid.Children[i];
                Grid.SetColumn(tile, i % columns);
                Grid.SetRow(tile, i / columns);
            }
        }
        Reflow(RootGrid.ActualWidth);
        grid.SizeChanged += (_, e) => Reflow(e.NewSize.Width);
        page.Children.Add(grid); scroll.Content = page; root.Children.Add(scroll);
    }

    private Grid PageShell(string? title, out Grid body)
    {
        RootGrid.Children.Clear();
        RootGrid.RowDefinitions.Clear(); RootGrid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto }); RootGrid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        if (title is null) { body = new Grid(); RootGrid.Children.Add(body); Grid.SetRowSpan(body, 2); return body; }
        var bar = new Grid { Margin = new Thickness(16, 10, 16, 10), ColumnSpacing = 12 };
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto }); bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) }); bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto }); bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var back = Controls.Button("Library", (_, _) => ShowLibrary());
        back.Content = new SymbolIcon(Symbol.Back);
        ToolTipService.SetToolTip(back, "Game library");
        var heading = new TextBlock { Text = title, FontSize = 19, FontWeight = FontWeights.SemiBold }; heading.VerticalAlignment = VerticalAlignment.Center;
        var newGame = Controls.Button("New game", async (_, _) => await NewGame());
        status = new TextBlock { FontSize = 14, TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center };
        bar.Children.Add(back); Grid.SetColumn(heading, 1); bar.Children.Add(heading); Grid.SetColumn(status, 2); bar.Children.Add(status);
        Grid.SetColumn(newGame, 3); bar.Children.Add(newGame); RootGrid.Children.Add(bar);
        content = new Grid { MinWidth = 1040, MinHeight = 660, RequestedTheme = ElementTheme.Dark };
        var felt = new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(255, 19, 76, 57)),
            Child = new Viewbox { Child = content, Stretch = Stretch.Uniform },
            CornerRadius = new CornerRadius(10), Margin = new Thickness(12, 0, 12, 12)
        };
        RootGrid.Children.Add(felt);
        Grid.SetRow(felt, 1);
        body = content; return body;
    }

    private async Task ShowGame(string game)
    {
        StopPlay();
        current = game;
        state = null;
        poolAim = 0;
        PageShell(GameTitle(game), out _);
        await Run("open");
    }

    private async Task Run(string action, Action<JsonObject>? configure = null)
    {
        if (current is null || busy || closed || poolAnimation.IsEnabled) return;
        var page = generation;
        timer.Stop();
        busy = true;
        content.IsHitTestVisible = false;
        try
        {
            var next = action == "open" ? await Engine.RestoreOrState(current) : await Engine.Send(current, action, configure);
            if (page != generation) return;
            state = next;
            if (current == "pool" && next["replay"] is not null) PlayPoolReplay();
            else RenderCurrent();
        }
        catch (Exception error)
        {
            if (error is IOException or TimeoutException or InvalidOperationException)
            {
                engine?.Dispose();
                engine = null;
            }
            if (page == generation)
            {
                await Error(error);
                if (!closed) ShowLibrary();
            }
        }
        finally
        {
            if (page == generation)
            {
                busy = false;
                content.IsHitTestVisible = true;
            }
        }
    }

    private void RenderCurrent()
    {
        content.Children.Clear(); if (state is null || current is null) return;
        switch (current)
        {
            case "solitaire": RenderSolitaire(); break;
            case "blackjack": RenderBlackjack(); break;
            case "durak": RenderDurak(); break;
            case "poker": RenderPoker(); break;
            case "pool": RenderPool(); break;
        }
    }

    private async Task NewGame()
    {
        if (current is null || busy || poolAnimation.IsEnabled) return;
        timer.Stop();
        switch (current)
        {
            case "solitaire": await NewSolitaire(); break;
            case "blackjack": await NewBlackjack(); break;
            case "durak": await NewDurak(); break;
            case "poker": await NewPoker(); break;
            case "pool": await NewPool(); break;
        }
    }

    private async Task<int?> OptionDialog(string title, string[] choices, int selected = 0)
    {
        var combo = new ComboBox { Width = 260 };
        foreach (var choice in choices) combo.Items.Add(choice);
        combo.SelectedIndex = selected;
        var dialog = new ContentDialog { Title = title, Content = combo, PrimaryButtonText = "Start", CloseButtonText = "Cancel", XamlRoot = RootGrid.XamlRoot };
        if (await dialog.ShowAsync() == ContentDialogResult.Primary) return combo.SelectedIndex;
        if (!closed) RenderCurrent();
        return null;
    }

    internal async Task SmokeTest()
    {
        var temp = Directory.CreateTempSubdirectory("Tabletop-");
        using var client = new EngineClient(temp.FullName);
        engine = client;
        try
        {
            foreach (var game in new[] { "pool", "solitaire", "durak", "poker", "blackjack", "pool" })
            {
                if (!File.Exists(Path.Combine(AppContext.BaseDirectory, "covers", game + ".png")))
                    throw new FileNotFoundException(game);
                await ShowGame(game);
                timer.Stop();
                if (game == "blackjack")
                {
                    await Run("bet", r => r["amount"] = 25);
                    await Run("deal");
                    for (int i = 0; i < 4; i++) await Run("advance");
                }
                if (game == "solitaire") await Run("draw");
                RootGrid.UpdateLayout();
                if (content.Children.Count == 0 || state?["game"]?.GetValue<string>() != game)
                    throw new InvalidOperationException("Failed to render " + game);
                ShowLibrary();
            }
        }
        finally { temp.Delete(true); }
    }

    private async Task Error(Exception error)
    {
        if (Environment.GetCommandLineArgs().Contains("--smoke-test")) Program.Report(error);
        timer.Stop(); var dialog = new ContentDialog { Title = "Tabletop engine", Content = error.Message, CloseButtonText = "Close", XamlRoot = RootGrid.XamlRoot };
        await dialog.ShowAsync();
    }

    private static string GameTitle(string game) => game switch
    {
        "pool" => "Pool", "poker" => "Poker", "blackjack" => "Blackjack", "durak" => "Durak", _ => "Solitaire",
    };

    private void BotTick(object? sender, object e)
    {
        timer.Stop(); if (current is null || state is null) return;
        _ = BotStep();
    }
    private async Task BotStep()
    {
        if (current == "durak" && state?["state"]?["actor"]?.GetValue<int>() is > 0) await Run("bot");
        else if (current == "poker")
        {
            if (state?["phase"]?.GetValue<string>() == "streetComplete") await Run("advance");
            else if (state?["options"]?["seat"]?.GetValue<int>() is > 0) await Run("bot");
        }
        else if (current == "blackjack" && state?["needsAdvance"]?.GetValue<bool>() == true) await Run("advance");
        else if (current == "pool" && state?["computer"]?.GetValue<bool>() == true) await Run("bot");
    }
}
