using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Animation;
using System.Text.Json.Nodes;
using Windows.UI.ViewManagement;

namespace Tabletop;

public sealed partial class MainWindow
{
    private sealed class SolitairePlacement
    {
        public int Code { get; init; }
        public bool Down { get; init; }
        public double X { get; init; }
        public double Y { get; init; }
        public int Z { get; init; }
        public int Column { get; init; }
        public int Order { get; init; }
        public string Zone { get; init; } = "";
        public RoutedEventHandler? Click { get; init; }
    }

    private readonly List<Storyboard> solitaireStoryboards = [];
    private readonly UISettings solitaireUISettings = new();
    private Dictionary<int, SolitairePlacement>? solitaireLayout;
    private Canvas? solitaireCanvas;
    private string solitaireAction = "open";
    private double solitaireCardWidth;
    private int solitaireMoveAnimationTotal;
    private int solitaireFlipAnimationTotal;

    private bool SolitaireAnimationsEnabled
    {
        get
        {
            try { return solitaireUISettings.AnimationsEnabled; }
            catch { return true; }
        }
    }

    private async Task NewSolitaire()
    {
        var draw = await OptionDialog("Klondike", ["Draw one", "Draw three"], 0);
        if (draw is not null) await Run("new", r => r["drawCount"] = draw == 1 ? 3 : 1);
    }

    private void RenderSolitaire()
    {
        CancelSolitaireAnimations();
        var game = state!["state"]!.AsObject();
        status.Text = $"Score {state!["score"]}  ·  Moves {state!["moves"]}";
        if (state!["won"]?.GetValue<bool>() == true) status.Text += "  ·  You win!";

        var page = new Grid();
        page.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        page.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var boardHost = new Grid();
        var canvas = new Canvas();
        AutomationProperties.SetName(canvas, "Klondike card table");
        var scroller = new ScrollViewer
        {
            Content = canvas,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Auto,
        };
        boardHost.Children.Add(scroller);
        page.Children.Add(boardHost);

        var commands = new CommandBar
        {
            DefaultLabelPosition = CommandBarDefaultLabelPosition.Right,
            HorizontalAlignment = HorizontalAlignment.Center,
            Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
            BorderThickness = new Thickness(0),
        };
        commands.PrimaryCommands.Add(Controls.Command(Symbol.Undo, "Undo", async (_, _) => await Run("undo")));
        commands.PrimaryCommands.Add(Controls.Command(Symbol.Redo, "Redo", async (_, _) => await Run("redo")));
        commands.PrimaryCommands.Add(Controls.Command(Symbol.Help, "Hint", async (_, _) => await Run("hint")));
        commands.PrimaryCommands.Add(Controls.Command(Symbol.Play, "Auto finish", async (_, _) => await Run("autoFinish")));
        Grid.SetRow(commands, 1);
        page.Children.Add(commands);
        content.Children.Add(page);

        solitaireCanvas = canvas;
        var layoutPending = true;
        var layoutWidth = 0.0;
        var layoutHeight = 0.0;
        void Arrange(double width, double height)
        {
            if (!ReferenceEquals(solitaireCanvas, canvas) || width <= 0 || height <= 0) return;
            if (!layoutPending && Math.Abs(layoutWidth - width) < 0.5 && Math.Abs(layoutHeight - height) < 0.5) return;
            var animate = layoutPending;
            layoutPending = false;
            layoutWidth = width;
            layoutHeight = height;
            LayoutSolitaire(width, height, animate);
        }
        boardHost.SizeChanged += (_, e) => Arrange(e.NewSize.Width, e.NewSize.Height);
        RootGrid.UpdateLayout();
        Arrange(boardHost.ActualWidth, boardHost.ActualHeight);
    }

    private void LayoutSolitaire(double width, double height, bool animate)
    {
        if (solitaireCanvas is null || state?["state"] is null) return;
        CancelSolitaireAnimations();
        width = Math.Max(280, width);
        height = Math.Max(240, height);
        var canvas = solitaireCanvas;
        canvas.Children.Clear();
        canvas.Width = width;
        canvas.Height = height;

        var game = state["state"]!.AsObject();
        var stock = game["stock"]!.AsArray();
        var waste = game["waste"]!.AsArray();
        var foundations = game["foundations"]!.AsArray();
        var tableau = game["tableau"]!.AsArray();
        var padding = Math.Clamp(width * 0.018, 8, 24);
        var gap = Math.Clamp(width * 0.012, 6, 16);
        var cardWidth = Math.Max(28, Math.Min(190, (width - padding * 2 - gap * 6) / 7));
        var cardHeight = cardWidth * 1.4;
        var usedWidth = cardWidth * 7 + gap * 6;
        var left = Math.Max(padding, (width - usedWidth) / 2);
        var top = Math.Clamp(cardWidth * 0.1, 8, 16);
        var tableauY = top + cardHeight + Math.Clamp(cardWidth * 0.16, 12, 25);
        var bottom = Math.Clamp(cardWidth * 0.06, 6, 12);
        solitaireCardWidth = cardWidth;

        double ColumnX(int column) => left + column * (cardWidth + gap);
        void Slot(int column, double y, string label, string glyph)
        {
            var content = Controls.Text(glyph, Math.Max(12, cardWidth * (label == "Tableau" ? 0.25 : 0.18)), Microsoft.UI.Text.FontWeights.SemiBold, Windows.UI.Color.FromArgb(145, 225, 235, 232));
            content.HorizontalAlignment = HorizontalAlignment.Center;
            content.VerticalAlignment = VerticalAlignment.Center;
            var slot = new Border
            {
                Width = cardWidth,
                Height = cardHeight,
                CornerRadius = new CornerRadius(3),
                Background = new SolidColorBrush(Windows.UI.Color.FromArgb(15, 255, 255, 255)),
                BorderBrush = new SolidColorBrush(Windows.UI.Color.FromArgb(105, 215, 229, 226)),
                BorderThickness = new Thickness(1),
                Child = content,
            };
            AutomationProperties.SetName(slot, label);
            Canvas.SetLeft(slot, ColumnX(column));
            Canvas.SetTop(slot, y);
            canvas.Children.Add(slot);
        }

        for (var column = 0; column < 7; column++)
        {
            var label = column == 0 ? "Stock" : column == 1 ? "Waste" : column >= 3 ? $"Foundation {Controls.Suits[column - 3]}" : "Empty column";
            var glyph = column == 0 ? "↻" : column == 1 ? "Waste" : column >= 3 ? Controls.Suits[column - 3] : "";
            Slot(column, top, label, glyph);
            Slot(column, tableauY, "Tableau", "K");
        }

        if (stock.Count == 0)
        {
            var recycle = new Button
            {
                Width = cardWidth,
                Height = cardHeight,
                Padding = new Thickness(0),
                BorderThickness = new Thickness(0),
                Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
                Style = (Style)Application.Current.Resources["TabletopCardButtonStyle"],
                IsEnabled = waste.Count > 0,
                IsTabStop = waste.Count > 0,
            };
            AutomationProperties.SetName(recycle, "Recycle waste into stock");
            ToolTipService.SetToolTip(recycle, "Recycle waste");
            recycle.Click += async (_, _) => await Run("recycle");
            Canvas.SetLeft(recycle, ColumnX(0));
            Canvas.SetTop(recycle, top);
            Canvas.SetZIndex(recycle, 5);
            canvas.Children.Add(recycle);
        }

        var placements = new List<SolitairePlacement>();
        for (var i = Math.Max(0, stock.Count - 3); i < stock.Count; i++)
        {
            var topCard = i == stock.Count - 1;
            placements.Add(new SolitairePlacement
            {
                Code = Controls.CardCode(stock[i]),
                Down = true,
                X = ColumnX(0),
                Y = top,
                Z = 10 + i,
                Column = 0,
                Order = i,
                Zone = "stock",
                Click = topCard ? async (_, _) => await Run("draw") : null,
            });
        }

        var wasteStart = Math.Max(0, waste.Count - 3);
        var wasteFan = Math.Min(12, cardWidth * 0.08);
        for (var i = wasteStart; i < waste.Count; i++)
        {
            var layer = i - wasteStart;
            var topCard = i == waste.Count - 1;
            placements.Add(new SolitairePlacement
            {
                Code = Controls.CardCode(waste[i]),
                Down = false,
                X = ColumnX(1) + layer * wasteFan,
                Y = top,
                Z = 20 + layer,
                Column = 1,
                Order = layer,
                Zone = "waste",
                Click = topCard ? async (_, _) => await Run("click", r => r["target"] = "waste") : null,
            });
        }

        for (var foundation = 0; foundation < 4; foundation++)
        {
            var foundationHeight = foundations[foundation]!.GetValue<int>();
            for (var rank = 0; rank < foundationHeight; rank++)
            {
                placements.Add(new SolitairePlacement
                {
                    Code = foundation * 13 + rank,
                    Down = false,
                    X = ColumnX(foundation + 3),
                    Y = top + rank * 0.18,
                    Z = 30 + rank,
                    Column = foundation + 3,
                    Order = rank,
                    Zone = "foundation",
                });
            }
        }

        var idealDownStep = cardWidth * 0.17;
        var idealUpStep = cardWidth * 0.25;
        var maxExtra = 0.0;
        foreach (var columnNode in tableau)
        {
            var column = columnNode!.AsObject();
            var extra = column["down"]!.AsArray().Count * idealDownStep + Math.Max(0, column["up"]!.AsArray().Count - 1) * idealUpStep;
            maxExtra = Math.Max(maxExtra, extra);
        }
        var availableExtra = Math.Max(0, height - tableauY - cardHeight - bottom);
        var spacingScale = maxExtra > 0 ? Math.Clamp(availableExtra / maxExtra, 0, 1) : 1;
        var downStep = idealDownStep * spacingScale;
        var upStep = idealUpStep * spacingScale;

        for (var columnIndex = 0; columnIndex < tableau.Count; columnIndex++)
        {
            var selectedColumn = columnIndex;
            var column = tableau[columnIndex]!.AsObject();
            var down = column["down"]!.AsArray();
            var up = column["up"]!.AsArray();
            var y = tableauY;
            var order = 0;
            foreach (var card in down)
            {
                placements.Add(new SolitairePlacement
                {
                    Code = Controls.CardCode(card),
                    Down = true,
                    X = ColumnX(columnIndex),
                    Y = y,
                    Z = 100 + columnIndex * 30 + order,
                    Column = columnIndex,
                    Order = order++,
                    Zone = "tableau",
                });
                y += downStep;
            }
            for (var i = 0; i < up.Count; i++)
            {
                var depth = up.Count - 1 - i;
                placements.Add(new SolitairePlacement
                {
                    Code = Controls.CardCode(up[i]),
                    Down = false,
                    X = ColumnX(columnIndex),
                    Y = y,
                    Z = 100 + columnIndex * 30 + order,
                    Column = columnIndex,
                    Order = order++,
                    Zone = "tableau",
                    Click = async (_, _) => await Run("click", r =>
                    {
                        r["target"] = "tableau";
                        r["column"] = selectedColumn;
                        r["depth"] = depth;
                    }),
                });
                y += upStep;
            }
        }

        var previous = solitaireAction == "new" ? null : solitaireLayout;
        var firstDeal = previous is null && solitaireAction is "open" or "new";
        var next = new Dictionary<int, SolitairePlacement>();
        foreach (var placement in placements) next[placement.Code] = placement;
        var won = state["won"]?.GetValue<bool>() == true;
        foreach (var placement in placements.OrderBy(p => p.Z))
        {
            var card = (CardControl)Controls.Card(placement.Code, placement.Down, placement.Click, cardWidth);
            if (placement.Zone == "stock" && placement.Click is not null)
                AutomationProperties.SetName(card, $"Stock, {stock.Count} cards. Draw");
            else if (placement.Zone == "waste" && placement.Click is not null)
                AutomationProperties.SetName(card, $"Waste, {AutomationProperties.GetName(card)}");
            Canvas.SetLeft(card, placement.X);
            Canvas.SetTop(card, placement.Y);
            Canvas.SetZIndex(card, placement.Z);
            canvas.Children.Add(card);
            if (!animate || !SolitaireAnimationsEnabled) continue;

            SolitairePlacement? oldPlacement = null;
            var hasPrevious = previous is not null && previous.TryGetValue(placement.Code, out oldPlacement);
            if (!firstDeal && !hasPrevious) continue;
            if (firstDeal && placement.Zone == "stock") continue;
            var fromX = firstDeal ? ColumnX(0) : oldPlacement!.X;
            var fromY = firstDeal ? top : oldPlacement!.Y;
            var oldDown = firstDeal || oldPlacement!.Down;
            var delay = firstDeal
                ? TimeSpan.FromMilliseconds(placement.Column * 55 + placement.Order * 32)
                : won && placement.Zone == "foundation"
                    ? TimeSpan.FromMilliseconds((placement.Code / 13) * 80 + (placement.Code % 13) * 24)
                    : TimeSpan.Zero;
            AnimateSolitaireCard(card, placement, fromX, fromY, oldDown, delay, won);
        }
        solitaireLayout = next;
        solitaireAction = "state";
    }

    private void AnimateSolitaireCard(CardControl card, SolitairePlacement placement, double fromX, double fromY, bool oldDown, TimeSpan delay, bool won)
    {
        var translateX = fromX - placement.X;
        var translateY = fromY - placement.Y;
        if (Math.Abs(translateX) > 0.1 || Math.Abs(translateY) > 0.1 || (won && placement.Zone == "foundation"))
        {
            var transform = new CompositeTransform { TranslateX = translateX, TranslateY = translateY };
            card.RenderTransform = transform;
            var storyboard = new Storyboard { BeginTime = delay };
            var duration = TimeSpan.FromMilliseconds(won ? 560 : 380);
            var xAnimation = new DoubleAnimation
            {
                To = 0,
                Duration = new Duration(duration),
                EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut },
            };
            Storyboard.SetTarget(xAnimation, transform);
            Storyboard.SetTargetProperty(xAnimation, "TranslateX");
            storyboard.Children.Add(xAnimation);
            if (won && placement.Zone == "foundation")
            {
                var yAnimation = new DoubleAnimationUsingKeyFrames();
                yAnimation.KeyFrames.Add(new EasingDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(TimeSpan.Zero), Value = translateY });
                yAnimation.KeyFrames.Add(new EasingDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(240)), Value = 0, EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } });
                yAnimation.KeyFrames.Add(new EasingDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(TimeSpan.FromMilliseconds(360)), Value = -Math.Max(0, Math.Min(14, placement.Y - 2)), EasingFunction = new QuadraticEase { EasingMode = EasingMode.EaseOut } });
                yAnimation.KeyFrames.Add(new EasingDoubleKeyFrame { KeyTime = KeyTime.FromTimeSpan(duration), Value = 0, EasingFunction = new QuadraticEase { EasingMode = EasingMode.EaseIn } });
                Storyboard.SetTarget(yAnimation, transform);
                Storyboard.SetTargetProperty(yAnimation, "TranslateY");
                storyboard.Children.Add(yAnimation);
            }
            else
            {
                var yAnimation = new DoubleAnimation
                {
                    To = 0,
                    Duration = new Duration(duration),
                    EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut },
                };
                Storyboard.SetTarget(yAnimation, transform);
                Storyboard.SetTargetProperty(yAnimation, "TranslateY");
                storyboard.Children.Add(yAnimation);
            }
            solitaireMoveAnimationTotal++;
            TrackSolitaireAnimation(storyboard);
        }
        if (oldDown != placement.Down)
        {
            card.SetFace(oldDown);
            var flip = card.Flip(placement.Down, delay + TimeSpan.FromMilliseconds(70), TimeSpan.FromMilliseconds(320));
            solitaireFlipAnimationTotal++;
            TrackSolitaireAnimation(flip);
        }
    }

    private void TrackSolitaireAnimation(Storyboard storyboard)
    {
        solitaireStoryboards.Add(storyboard);
        storyboard.Completed += (_, _) => solitaireStoryboards.Remove(storyboard);
        storyboard.Begin();
    }

    private void CancelSolitaireAnimations()
    {
        foreach (var storyboard in solitaireStoryboards.ToArray()) storyboard.Stop();
        solitaireStoryboards.Clear();
    }

    private bool SolitaireLayoutFits()
    {
        if (solitaireLayout is null || solitaireCanvas is null) return false;
        var height = solitaireCardWidth * 1.4;
        return solitaireLayout.Values.All(p => p.X >= -0.01 && p.Y >= -0.01 && p.X + solitaireCardWidth <= solitaireCanvas.Width + 0.01 && p.Y + height <= solitaireCanvas.Height + 0.01);
    }
}
