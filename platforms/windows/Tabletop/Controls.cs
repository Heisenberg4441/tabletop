using Microsoft.UI;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Shapes;
using System.Text.Json.Nodes;
using Windows.UI;
using Windows.UI.Text;
using Windows.UI.ViewManagement;

namespace Tabletop;

public sealed class CardControl : Button
{
    private static readonly string[] RankNames = ["Ace", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine", "Ten", "Jack", "Queen", "King"];
    private static readonly string[] SuitNames = ["clubs", "diamonds", "hearts", "spades"];
    private static readonly UISettings InteractionSettings = new();
    private readonly int code;
    private readonly Grid faceHost = new();
    private readonly Grid front;
    private readonly Grid back;
    private readonly PlaneProjection flipProjection = new();
    private readonly PlaneProjection frontProjection = new();
    private readonly PlaneProjection backProjection = new();
    private readonly CompositeTransform interactionTransform = new();

    internal CardControl(int code, bool down, double width)
    {
        this.code = code;
        var height = width * 1.4;
        Width = width;
        Height = height;
        Padding = new Thickness(0);
        BorderThickness = new Thickness(0);
        Background = new SolidColorBrush(Colors.Transparent);
        CornerRadius = new CornerRadius(3);
        MinWidth = 0;
        MinHeight = 0;
        HorizontalContentAlignment = HorizontalAlignment.Stretch;
        VerticalContentAlignment = VerticalAlignment.Stretch;
        UseSystemFocusVisuals = true;
        FocusVisualMargin = new Thickness(3);

        var root = new Grid { Width = width, Height = height, RenderTransform = interactionTransform };
        root.Children.Add(new Border
        {
            Margin = new Thickness(1, 2, 0, 0),
            CornerRadius = new CornerRadius(3),
            Background = new SolidColorBrush(Color.FromArgb(45, 0, 0, 0)),
        });
        faceHost.Projection = flipProjection;
        front = Face(code, width, height);
        back = Back(width, height);
        front.Projection = frontProjection;
        back.Projection = backProjection;
        faceHost.Children.Add(front);
        faceHost.Children.Add(back);
        root.Children.Add(faceHost);
        Content = root;
        SetFace(down);

        PointerEntered += (_, _) => AnimateInteraction(-2, 1);
        PointerExited += (_, _) => AnimateInteraction(0, 1);
        PointerPressed += (_, _) => AnimateInteraction(0, 0.985);
        PointerReleased += (_, _) => AnimateInteraction(-2, 1);
        PointerCanceled += (_, _) => AnimateInteraction(0, 1);
        LostFocus += (_, _) => AnimateInteraction(0, 1);
    }

    public bool IsFaceDown { get; private set; }

    public void SetFace(bool down)
    {
        IsFaceDown = down;
        flipProjection.RotationY = 0;
        frontProjection.RotationY = 0;
        backProjection.RotationY = 0;
        front.Visibility = down ? Visibility.Collapsed : Visibility.Visible;
        back.Visibility = down ? Visibility.Visible : Visibility.Collapsed;
        AutomationProperties.SetName(this, down ? "Face-down card" : $"{RankNames[code % 13]} of {SuitNames[code / 13]}");
    }

    internal Storyboard Flip(bool down, TimeSpan beginTime, TimeSpan duration)
    {
        var incoming = down ? back : front;
        var incomingProjection = down ? backProjection : frontProjection;
        flipProjection.RotationY = 0;
        frontProjection.RotationY = down ? 0 : 180;
        backProjection.RotationY = down ? 180 : 0;
        front.Visibility = IsFaceDown ? Visibility.Collapsed : Visibility.Visible;
        back.Visibility = IsFaceDown ? Visibility.Visible : Visibility.Collapsed;
        incoming.Visibility = Visibility.Collapsed;
        incomingProjection.RotationY = 180;

        var storyboard = new Storyboard { BeginTime = beginTime };
        var rotation = new DoubleAnimation
        {
            From = 0,
            To = 180,
            Duration = new Duration(duration),
            EasingFunction = new QuadraticEase { EasingMode = EasingMode.EaseInOut },
        };
        Storyboard.SetTarget(rotation, flipProjection);
        Storyboard.SetTargetProperty(rotation, "RotationY");
        storyboard.Children.Add(rotation);

        var halfway = KeyTime.FromTimeSpan(TimeSpan.FromTicks(duration.Ticks / 2));
        var frontVisibility = new ObjectAnimationUsingKeyFrames();
        frontVisibility.KeyFrames.Add(new DiscreteObjectKeyFrame { KeyTime = halfway, Value = down ? Visibility.Collapsed : Visibility.Visible });
        Storyboard.SetTarget(frontVisibility, front);
        Storyboard.SetTargetProperty(frontVisibility, "Visibility");
        storyboard.Children.Add(frontVisibility);
        var backVisibility = new ObjectAnimationUsingKeyFrames();
        backVisibility.KeyFrames.Add(new DiscreteObjectKeyFrame { KeyTime = halfway, Value = down ? Visibility.Visible : Visibility.Collapsed });
        Storyboard.SetTarget(backVisibility, back);
        Storyboard.SetTargetProperty(backVisibility, "Visibility");
        storyboard.Children.Add(backVisibility);
        storyboard.Completed += (_, _) => SetFace(down);
        return storyboard;
    }

    private void AnimateInteraction(double y, double scale)
    {
        if (!InteractionSettings.AnimationsEnabled)
        {
            interactionTransform.TranslateY = 0;
            interactionTransform.ScaleX = 1;
            interactionTransform.ScaleY = 1;
            return;
        }
        var storyboard = new Storyboard();
        var duration = new Duration(TimeSpan.FromMilliseconds(80));
        var translate = new DoubleAnimation { To = y, Duration = duration };
        Storyboard.SetTarget(translate, interactionTransform);
        Storyboard.SetTargetProperty(translate, "TranslateY");
        storyboard.Children.Add(translate);
        var scaleX = new DoubleAnimation { To = scale, Duration = duration };
        Storyboard.SetTarget(scaleX, interactionTransform);
        Storyboard.SetTargetProperty(scaleX, "ScaleX");
        storyboard.Children.Add(scaleX);
        var scaleY = new DoubleAnimation { To = scale, Duration = duration };
        Storyboard.SetTarget(scaleY, interactionTransform);
        Storyboard.SetTargetProperty(scaleY, "ScaleY");
        storyboard.Children.Add(scaleY);
        storyboard.Begin();
    }

    private static Grid Face(int code, double width, double height)
    {
        var border = new Border
        {
            Width = width,
            Height = height,
            CornerRadius = new CornerRadius(3),
            Background = new SolidColorBrush(Color.FromArgb(255, 252, 252, 250)),
            BorderBrush = new SolidColorBrush(Color.FromArgb(255, 185, 190, 196)),
            BorderThickness = new Thickness(1),
        };
        var grid = new Grid();
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        grid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(1, GridUnitType.Star) });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var color = code / 13 is 1 or 2 ? Color.FromArgb(255, 190, 28, 45) : Color.FromArgb(255, 20, 24, 29);
        var top = Index(code, width, color);
        top.HorizontalAlignment = HorizontalAlignment.Left;
        top.Margin = new Thickness(Math.Max(4, width * 0.065), Math.Max(3, width * 0.04), 0, 0);
        grid.Children.Add(top);
        var centre = Controls.Text(Controls.Suits[code / 13], Math.Max(18, width * 0.46), FontWeights.Normal, color);
        centre.HorizontalAlignment = HorizontalAlignment.Center;
        centre.VerticalAlignment = VerticalAlignment.Center;
        centre.TextWrapping = TextWrapping.NoWrap;
        Grid.SetRow(centre, 1);
        grid.Children.Add(centre);
        var bottom = Index(code, width, color);
        bottom.RenderTransform = new RotateTransform { Angle = 180 };
        bottom.RenderTransformOrigin = new Windows.Foundation.Point(0.5, 0.5);
        bottom.HorizontalAlignment = HorizontalAlignment.Right;
        bottom.Margin = new Thickness(0, 0, Math.Max(4, width * 0.065), Math.Max(3, width * 0.04));
        Grid.SetRow(bottom, 2);
        grid.Children.Add(bottom);
        border.Child = grid;
        var host = new Grid { Width = width, Height = height };
        host.Children.Add(border);
        return host;
    }

    private static StackPanel Index(int code, double width, Color color)
    {
        var panel = new StackPanel { Orientation = Orientation.Horizontal, Spacing = Math.Max(1, width * 0.015) };
        var rank = Controls.Text(Controls.Ranks[code % 13], Math.Max(10, width * 0.205), FontWeights.SemiBold, color);
        rank.TextWrapping = TextWrapping.NoWrap;
        rank.LineHeight = Math.Max(12, width * 0.23);
        panel.Children.Add(rank);
        var suit = Controls.Text(Controls.Suits[code / 13], Math.Max(9, width * 0.17), FontWeights.Normal, color);
        suit.TextWrapping = TextWrapping.NoWrap;
        suit.VerticalAlignment = VerticalAlignment.Center;
        panel.Children.Add(suit);
        return panel;
    }

    private static Grid Back(double width, double height)
    {
        var host = new Grid { Width = width, Height = height };
        var outer = new Border
        {
            Width = width,
            Height = height,
            CornerRadius = new CornerRadius(3),
            Background = new SolidColorBrush(Color.FromArgb(255, 245, 248, 252)),
            BorderBrush = new SolidColorBrush(Color.FromArgb(255, 185, 190, 196)),
            BorderThickness = new Thickness(1),
            Padding = new Thickness(Math.Max(3, width * 0.045)),
        };
        var inner = new Border
        {
            CornerRadius = new CornerRadius(1),
            Background = new SolidColorBrush(Color.FromArgb(255, 35, 76, 125)),
            BorderBrush = new SolidColorBrush(Color.FromArgb(255, 153, 190, 226)),
            BorderThickness = new Thickness(1),
        };
        var pattern = new Canvas { Width = Math.Max(20, width * 0.84), Height = Math.Max(28, height * 0.88) };
        var lineColor = Color.FromArgb(85, 190, 216, 241);
        var step = Math.Max(9, width * 0.13);
        for (var offset = -pattern.Height; offset < pattern.Width + pattern.Height; offset += step)
        {
            var first = new Line { X1 = offset, Y1 = 0, X2 = offset + pattern.Height, Y2 = pattern.Height, Stroke = new SolidColorBrush(lineColor), StrokeThickness = 0.65 };
            var second = new Line { X1 = offset, Y1 = pattern.Height, X2 = offset + pattern.Height, Y2 = 0, Stroke = new SolidColorBrush(lineColor), StrokeThickness = 0.65 };
            pattern.Children.Add(first);
            pattern.Children.Add(second);
        }
        pattern.Clip = new RectangleGeometry { Rect = new Windows.Foundation.Rect(0, 0, pattern.Width, pattern.Height) };
        inner.Child = pattern;
        outer.Child = inner;
        host.Children.Add(outer);
        var mark = new Border
        {
            Width = Math.Max(14, width * 0.22),
            Height = Math.Max(14, width * 0.22),
            Background = new SolidColorBrush(Color.FromArgb(255, 35, 76, 125)),
            BorderBrush = new SolidColorBrush(Color.FromArgb(220, 225, 238, 248)),
            BorderThickness = new Thickness(1),
            RenderTransform = new RotateTransform { Angle = 45 },
        };
        host.Children.Add(mark);
        return host;
    }
}

public static class Controls
{
    public static readonly string[] Suits = ["♣", "♦", "♥", "♠"];
    public static readonly string[] Ranks = ["A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"];

    public static int CardCode(JsonNode? node)
    {
        if (node is JsonValue value && value.TryGetValue<int>(out var raw)) return raw % 52;
        return node?["code"]?.GetValue<int>() ?? 0;
    }

    public static TextBlock Text(string text, double size = 14, FontWeight? weight = null, Color? color = null) => new()
    {
        Text = text,
        FontFamily = new FontFamily("Segoe UI"),
        FontSize = size,
        FontWeight = weight ?? FontWeights.Normal,
        Foreground = new SolidColorBrush(color ?? Color.FromArgb(255, 242, 242, 238)),
        TextWrapping = TextWrapping.Wrap,
    };

    public static Button Button(string text, RoutedEventHandler click, bool primary = false)
    {
        var button = new Button { Content = text, MinHeight = 36, Padding = new Thickness(16, 7, 16, 7) };
        if (primary) button.Style = (Style)Application.Current.Resources["AccentButtonStyle"];
        button.Click += click;
        return button;
    }

    public static Button IconButton(Symbol symbol, string accessibleName, RoutedEventHandler click)
    {
        var button = new Button
        {
            Content = new SymbolIcon(symbol),
            MinWidth = 40,
            MinHeight = 36,
            Padding = new Thickness(10, 6, 10, 6),
        };
        AutomationProperties.SetName(button, accessibleName);
        ToolTipService.SetToolTip(button, accessibleName);
        button.Click += click;
        return button;
    }

    public static AppBarButton Command(Symbol symbol, string label, RoutedEventHandler click)
    {
        var button = new AppBarButton { Icon = new SymbolIcon(symbol), Label = label };
        AutomationProperties.SetName(button, label);
        button.Click += click;
        return button;
    }

    public static Button Card(int code, bool down, RoutedEventHandler? click = null, double width = 82)
    {
        var button = new CardControl(code, down, width);
        button.IsTabStop = click is not null;
        button.IsHitTestVisible = click is not null;
        if (click is not null) button.Click += click;
        return button;
    }

    public static StackPanel Row(params UIElement[] children)
    {
        var panel = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10, HorizontalAlignment = HorizontalAlignment.Center };
        foreach (var child in children) panel.Children.Add(child);
        return panel;
    }

    public static Border Panel(UIElement child) => new()
    {
        Child = child,
        Padding = new Thickness(16),
        CornerRadius = new CornerRadius(4),
        Background = new SolidColorBrush(Color.FromArgb(220, 25, 31, 34)),
        BorderBrush = new SolidColorBrush(Color.FromArgb(50, 255, 255, 255)),
        BorderThickness = new Thickness(1),
    };
}
