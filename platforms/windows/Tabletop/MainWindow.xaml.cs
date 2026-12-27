using Microsoft.UI;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Automation;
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
        RootGrid.FontFamily = new FontFamily("Segoe UI");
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
        CancelSolitaireAnimations();
        solitaireLayout = null;
        solitaireCanvas = null;
        solitaireAction = "open";
    }

    private void ShowLibrary()
    {
        StopPlay(); current = null; state = null;
        var root = PageShell(null, out _);
        var scroll = new ScrollViewer
        {
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
        };
        var page = new StackPanel { Spacing = 22, Margin = new Thickness(32), MaxWidth = 1280 };
        page.Children.Add(new TextBlock { Text = "TABLETOP", FontSize = 12, FontWeight = FontWeights.SemiBold, Opacity = 0.7, CharacterSpacing = 120 });
        var heading = new StackPanel { Spacing = 6, Margin = new Thickness(0, -12, 0, 4) };
        heading.Children.Add(new TextBlock { Text = "Game library", FontSize = 34, FontWeight = FontWeights.SemiBold });
        heading.Children.Add(new TextBlock { Text = "Choose a table and make your move.", FontSize = 15, Opacity = 0.75, TextWrapping = TextWrapping.Wrap });
        page.Children.Add(heading);
        var grid = new Grid { ColumnSpacing = 16, RowSpacing = 16 };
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
                Padding = new Thickness(0),
                CornerRadius = new CornerRadius(4),
                HorizontalAlignment = HorizontalAlignment.Stretch,
                VerticalAlignment = VerticalAlignment.Stretch,
                HorizontalContentAlignment = HorizontalAlignment.Stretch,
                VerticalContentAlignment = VerticalAlignment.Top,
            };
            AutomationProperties.SetName(tile, $"{GameTitle(game.id)}. {game.subtitle}");
            var panel = new StackPanel();
            var path = Path.Combine(AppContext.BaseDirectory, "covers", game.id + ".png");
            panel.Children.Add(new Image { Height = 176, Source = new BitmapImage(new Uri(path)), Stretch = Stretch.UniformToFill });
            var copy = new StackPanel { Spacing = 5, Margin = new Thickness(18, 15, 18, 18) };
            copy.Children.Add(new TextBlock { Text = GameTitle(game.id), FontSize = 20, FontWeight = FontWeights.SemiBold });
            copy.Children.Add(new TextBlock { Text = game.subtitle, Opacity = 0.75, TextWrapping = TextWrapping.Wrap });
            panel.Children.Add(copy);
            tile.Content = panel;
            tile.Click += async (_, _) => await ShowGame(game.id);
            grid.Children.Add(tile);
        }
        void Reflow(double width)
        {
            int columns = Math.Clamp((int)(width / 320), 1, 3);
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
        scroll.SizeChanged += (_, e) =>
        {
            var margin = e.NewSize.Width < 640 ? 18 : 32;
            page.Margin = new Thickness(margin, 24, margin, 32);
            ((TextBlock)heading.Children[0]).FontSize = e.NewSize.Width < 520 ? 28 : 34;
        };
        page.Children.Add(grid);
        scroll.Content = page;
        root.Children.Add(scroll);
    }

    private Grid PageShell(string? title, out Grid body)
    {
        RootGrid.Children.Clear();
        RootGrid.RowDefinitions.Clear();
        RootGrid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        RootGrid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        if (title is null) { body = new Grid(); RootGrid.Children.Add(body); Grid.SetRowSpan(body, 2); return body; }

        var header = new Border
        {
            Margin = new Thickness(12, 8, 12, 8),
            Padding = new Thickness(10, 7, 10, 7),
            CornerRadius = new CornerRadius(4),
            Background = (Brush)Application.Current.Resources["LayerFillColorDefaultBrush"],
            BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
            BorderThickness = new Thickness(1),
        };
        var bar = new Grid { ColumnSpacing = 12 };
        bar.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        bar.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        bar.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var back = Controls.IconButton(Symbol.Back, "Game library", (_, _) => ShowLibrary());
        var heading = new TextBlock { Text = title, FontSize = 20, FontWeight = FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center };
        var newGame = Controls.Button("New game", async (_, _) => await NewGame());
        var newGameContent = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
        newGameContent.Children.Add(new SymbolIcon(Symbol.Refresh));
        var newGameLabel = new TextBlock { Text = "New game", VerticalAlignment = VerticalAlignment.Center };
        newGameContent.Children.Add(newGameLabel);
        newGame.Content = newGameContent;
        AutomationProperties.SetName(newGame, "New game");
        status = new TextBlock
        {
            FontSize = 14,
            TextWrapping = TextWrapping.Wrap,
            TextTrimming = TextTrimming.CharacterEllipsis,
            VerticalAlignment = VerticalAlignment.Center,
            HorizontalAlignment = HorizontalAlignment.Right,
            MaxLines = 2,
        };
        bar.Children.Add(back);
        Grid.SetColumn(heading, 1);
        bar.Children.Add(heading);
        Grid.SetColumn(status, 2);
        bar.Children.Add(status);
        Grid.SetColumn(newGame, 3);
        bar.Children.Add(newGame);
        void ReflowHeader(double width)
        {
            var narrow = width < 760;
            Grid.SetRow(status, narrow ? 1 : 0);
            Grid.SetColumn(status, narrow ? 0 : 2);
            Grid.SetColumnSpan(status, narrow ? 4 : 1);
            status.Margin = narrow ? new Thickness(48, 5, 0, 0) : new Thickness(12, 0, 12, 0);
            status.HorizontalAlignment = narrow ? HorizontalAlignment.Left : HorizontalAlignment.Right;
            newGameLabel.Visibility = width < 520 ? Visibility.Collapsed : Visibility.Visible;
            heading.FontSize = width < 520 ? 17 : 20;
        }
        ReflowHeader(RootGrid.ActualWidth);
        bar.SizeChanged += (_, e) => ReflowHeader(e.NewSize.Width);
        header.Child = bar;
        RootGrid.Children.Add(header);

        content = new Grid { RequestedTheme = ElementTheme.Dark };
        UIElement tableContent = content;
        if (current != "solitaire")
        {
            content.MinWidth = 1040;
            content.MinHeight = 660;
            tableContent = new Viewbox { Child = content, Stretch = Stretch.Uniform };
        }
        var felt = new Border
        {
            Background = new SolidColorBrush(Color.FromArgb(255, 20, 74, 59)),
            Child = tableContent,
            CornerRadius = new CornerRadius(4),
            BorderBrush = new SolidColorBrush(Color.FromArgb(80, 230, 240, 238)),
            BorderThickness = new Thickness(1),
            Margin = new Thickness(12, 0, 12, 12),
        };
        RootGrid.Children.Add(felt);
        Grid.SetRow(felt, 1);
        body = content;
        return body;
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
            if (current == "solitaire") solitaireAction = action;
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
                if (game == "solitaire")
                {
                    Grid BoardHost()
                    {
                        if (solitaireCanvas?.Parent is ScrollViewer { Parent: Grid host }) return host;
                        throw new InvalidOperationException("Klondike board host was not mounted.");
                    }
                    void ResizeBoard(double width, double height)
                    {
                        var canvas = solitaireCanvas ?? throw new InvalidOperationException("Klondike canvas was not rendered.");
                        var moves = solitaireMoveAnimationTotal;
                        var flips = solitaireFlipAnimationTotal;
                        var host = BoardHost();
                        host.Width = width;
                        host.Height = height;
                        RootGrid.UpdateLayout();
                        if (Math.Abs(host.ActualWidth - width) >= 0.5 || Math.Abs(host.ActualHeight - height) >= 0.5)
                            throw new InvalidOperationException("Klondike board host did not adopt the smoke-test dimensions.");
                        if (!ReferenceEquals(canvas, solitaireCanvas) || moves != solitaireMoveAnimationTotal || flips != solitaireFlipAnimationTotal)
                            throw new InvalidOperationException("Resizing caused a full Klondike refresh.");
                        if (Math.Abs(canvas.Width - host.ActualWidth) >= 0.5 || Math.Abs(canvas.Height - host.ActualHeight) >= 0.5)
                            throw new InvalidOperationException("Klondike canvas does not match its mounted viewport.");
                        if (!SolitaireLayoutFits()) throw new InvalidOperationException($"Klondike cards escaped the {width}-pixel viewport.");
                    }

                    RootGrid.UpdateLayout();
                    var dealStoryboards = solitaireStoryboards.Count;
                    RootGrid.UpdateLayout();
                    if (SolitaireAnimationsEnabled && (solitaireMoveAnimationTotal == 0 || solitaireFlipAnimationTotal == 0))
                        throw new InvalidOperationException("Klondike deal animations were not scheduled.");
                    if (SolitaireAnimationsEnabled && (dealStoryboards == 0 || solitaireStoryboards.Count != dealStoryboards))
                        throw new InvalidOperationException("The initial mounted layout cancelled Klondike deal animations.");
                    var initialHost = BoardHost();
                    if (solitaireCanvas is null || Math.Abs(solitaireCanvas.Width - initialHost.ActualWidth) >= 0.5 || Math.Abs(solitaireCanvas.Height - initialHost.ActualHeight) >= 0.5)
                        throw new InvalidOperationException("The initial Klondike deal did not use mounted dimensions.");
                    await Run("draw");
                    var drawMoves = solitaireMoveAnimationTotal;
                    while (state!["state"]!["stock"]!.AsArray().Count > 0) await Run("draw");
                    await Run("recycle");
                    await Run("undo");
                    await Run("redo");
                    ResizeBoard(1120, 700);
                    if (solitaireCardWidth < 130 || solitaireCardWidth > 155)
                        throw new InvalidOperationException($"Unexpected Klondike card width: {solitaireCardWidth}.");
                    if (solitaireLayout!.Values.Where(p => p.Zone == "tableau").Select(p => p.Column).Distinct().Count() != 7)
                        throw new InvalidOperationException("Klondike did not lay out seven tableau columns.");
                    ResizeBoard(900, 560);
                    ResizeBoard(1440, 800);
                    if (solitaireCardWidth <= 155 || solitaireCardWidth > 190)
                        throw new InvalidOperationException("Klondike did not use generous cards in the wide viewport.");
                    if (SolitaireAnimationsEnabled && (solitaireMoveAnimationTotal <= drawMoves || solitaireFlipAnimationTotal < 2))
                        throw new InvalidOperationException("Klondike move, recycle, or history animations were not scheduled.");
                }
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
