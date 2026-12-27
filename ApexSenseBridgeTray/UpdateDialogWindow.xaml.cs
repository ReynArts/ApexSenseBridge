using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace ApexSenseBridgeTray
{
    public enum UpdateDialogKind
    {
        Info,
        Warning,
        Error,
        Success,
        Update
    }

    /// <summary>
    /// Dark console-style replacement for the standard Windows MessageBox used by
    /// the update flow. Keeps the same icon/language and keyboard conventions
    /// (Esc = secondary/close, Enter = primary action).
    /// </summary>
    public partial class UpdateDialogWindow : Window
    {
        public bool Result { get; private set; }

        public UpdateDialogWindow(string windowTitle, string message, UpdateDialogKind kind,
                                  string primaryText, string secondaryText)
            : this(windowTitle, message, kind, primaryText, secondaryText, null)
        {
        }

        public UpdateDialogWindow(string windowTitle, string message, UpdateDialogKind kind,
                                  string primaryText, string secondaryText, string subtitle)
            : this(windowTitle, message, kind, primaryText, secondaryText, subtitle, null)
        {
        }

        public UpdateDialogWindow(string windowTitle, string message, UpdateDialogKind kind,
                                  string primaryText, string secondaryText, string subtitle,
                                  IEnumerable<ReleaseHighlight> highlights)
        {
            InitializeComponent();
            WindowCorners.ApplyRounded(this);
            if (!string.IsNullOrWhiteSpace(windowTitle)) Title = windowTitle;
            TxtSubtitle.Text = string.IsNullOrWhiteSpace(subtitle)
                ? LocalizationManager.Get("Loc_UpdateDialogSubtitle")
                : subtitle;
            TxtMessage.Text = message ?? string.Empty;
            BtnPrimary.Content = string.IsNullOrWhiteSpace(primaryText)
                ? LocalizationManager.Get("Loc_UpdateDialogOk")
                : primaryText;
            if (string.IsNullOrWhiteSpace(secondaryText))
            {
                BtnSecondary.Visibility = Visibility.Collapsed;
            }
            else
            {
                BtnSecondary.Content = secondaryText;
                BtnSecondary.Visibility = Visibility.Visible;
            }
            ApplyKind(kind);
            RenderHighlights(highlights);
            Loaded += delegate { try { Activate(); } catch { } };
        }

        // NEW! rows are blue, FIX! rows are yellow, both as a tinted row and as
        // a bright badge/text. Data comes from the "Главное в обновлении"
        // block at the start of the GitHub release (API body or release page).
        private void RenderHighlights(IEnumerable<ReleaseHighlight> highlights)
        {
            HighlightsPanel.Children.Clear();
            var count = 0;
            if (highlights != null)
            {
                foreach (var highlight in highlights)
                {
                    if (highlight == null || string.IsNullOrWhiteSpace(highlight.Text)) continue;
                    if (count >= 12) break;
                    ++count;
                    var isFix = string.Equals(highlight.Kind, "FIX", StringComparison.OrdinalIgnoreCase);
                    Brush accent = Freeze(isFix ? "#FACC15" : "#7DB7FF");
                    Brush badgeBackground = Freeze(isFix ? "#38F59E0B" : "#3D2F80FF");
                    Brush textBrush = Freeze("#EEF3FF");
                    var row = new Border
                    {
                        Background = Brushes.Transparent,
                        CornerRadius = new CornerRadius(0),
                        Padding = new Thickness(0, 1, 0, 1),
                        Margin = new Thickness(0, 0, 0, 6)
                    };
                    var grid = new Grid();
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
                    var badge = new Border
                    {
                        Background = badgeBackground,
                        CornerRadius = new CornerRadius(4),
                        Padding = new Thickness(6, 1, 6, 1),
                        Margin = new Thickness(0, 2, 8, 0),
                        VerticalAlignment = VerticalAlignment.Top,
                        Child = new TextBlock
                        {
                            Text = string.IsNullOrWhiteSpace(highlight.Label)
                                ? (isFix ? "FIX!" : "NEW!")
                                : highlight.Label,
                            Foreground = accent,
                            FontWeight = FontWeights.Bold,
                            FontSize = 10.5,
                            FontFamily = new FontFamily("Segoe UI Variable Display, Segoe UI, sans-serif")
                        }
                    };
                    var text = new TextBlock
                    {
                        Text = highlight.Text,
                        Foreground = textBrush,
                        TextWrapping = TextWrapping.Wrap,
                        FontSize = 12.5,
                        LineHeight = 19,
                        FontFamily = new FontFamily("Segoe UI Variable Display, Segoe UI, sans-serif")
                    };
                    Grid.SetColumn(badge, 0);
                    Grid.SetColumn(text, 1);
                    grid.Children.Add(badge);
                    grid.Children.Add(text);
                    row.Child = grid;
                    HighlightsPanel.Children.Add(row);
                }
            }
            HighlightsSection.Visibility = count > 0 ? Visibility.Visible : Visibility.Collapsed;
        }

        private void ApplyKind(UpdateDialogKind kind)
        {
            string accent;
            string halo;
            string glyph;
            switch (kind)
            {
                case UpdateDialogKind.Warning:
                    accent = "#FBBF24"; halo = "#33F59E0B";
                    glyph = "M 12,3 L 22,20 L 2,20 Z M 12,9 L 12,14 M 12,17 L 12,18";
                    break;
                case UpdateDialogKind.Error:
                    accent = "#FCA5A5"; halo = "#33EF4444";
                    glyph = "M 12,2 A 10,10 0 1 0 12.001,2 Z M 8,8 L 16,16 M 16,8 L 8,16";
                    break;
                case UpdateDialogKind.Success:
                    accent = "#6EE7B7"; halo = "#3334D399";
                    glyph = "M 12,2 A 10,10 0 1 0 12.001,2 Z M 7.5,12.5 L 10.8,15.8 L 16.5,9";
                    break;
                case UpdateDialogKind.Update:
                    accent = "#8DB7FF"; halo = "#331E6FE8";
                    // Clear download/install-update arrow instead of the old
                    // ambiguous circular-arrows sign.
                    glyph = "M 12,3 L 12,15 M 7,10 L 12,15 L 17,10 M 4,19 L 20,19";
                    break;
                case UpdateDialogKind.Info:
                default:
                    accent = "#8DB7FF"; halo = "#331E6FE8";
                    glyph = "M 12,2 A 10,10 0 1 0 12.001,2 Z M 12,11 L 12,17 M 12,7.3 L 12,7.8";
                    break;
            }
            IconTile.Background = Freeze(halo);
            IconGlyph.Stroke = Freeze(accent);
            IconGlyph.Data = Geometry.Parse(glyph);
        }

        private static Brush Freeze(string hex)
        {
            var brush = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex));
            brush.Freeze();
            return brush;
        }

        private void OnHeaderMouseLeftButtonDown(object sender, MouseButtonEventArgs e)
        {
            if (e.ButtonState != MouseButtonState.Pressed) return;
            try { DragMove(); } catch { }
        }

        private void OnHighlightsMouseWheel(object sender, MouseWheelEventArgs e)
        {
            if (HighlightsScroll.ScrollableHeight <= 0.0) return;
            var amount = Math.Max(1.0, Math.Abs(e.Delta) / 3.0);
            HighlightsScroll.ScrollToVerticalOffset(
                HighlightsScroll.VerticalOffset - Math.Sign(e.Delta) * amount);
            e.Handled = true;
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape)
            {
                e.Handled = true;
                Finish(false);
            }
            else if (e.Key == Key.Enter)
            {
                e.Handled = true;
                Finish(true);
            }
        }

        private void OnPrimaryClick(object sender, RoutedEventArgs e) { Finish(true); }
        private void OnSecondaryClick(object sender, RoutedEventArgs e) { Finish(false); }
        private void OnCloseClick(object sender, RoutedEventArgs e) { Finish(false); }

        private void Finish(bool result)
        {
            Result = result;
            try { DialogResult = result; }
            catch { Close(); }
        }
    }

    internal static class UpdateDialog
    {
        public static void ShowInfo(string title, string message, string subtitle = null)
        {
            Show(title, message, UpdateDialogKind.Info,
                LocalizationManager.Get("Loc_UpdateDialogOk"), null, subtitle);
        }

        public static void ShowWarning(string title, string message, string subtitle = null)
        {
            Show(title, message, UpdateDialogKind.Warning,
                LocalizationManager.Get("Loc_UpdateDialogOk"), null, subtitle);
        }

        public static void ShowError(string title, string message, string subtitle = null)
        {
            Show(title, message, UpdateDialogKind.Error,
                LocalizationManager.Get("Loc_UpdateDialogOk"), null, subtitle);
        }

        public static void ShowSuccess(string title, string message, string subtitle = null)
        {
            Show(title, message, UpdateDialogKind.Success,
                LocalizationManager.Get("Loc_UpdateDialogOk"), null, subtitle);
        }

        public static bool ShowUpdatePrompt(string title, string message)
        {
            return ShowUpdatePrompt(title, message, null);
        }

        public static bool ShowUpdatePrompt(string title, string message,
                                            IEnumerable<ReleaseHighlight> highlights)
        {
            return Show(title, message, UpdateDialogKind.Update,
                LocalizationManager.Get("Loc_UpdateDialogUpdateNow"),
                LocalizationManager.Get("Loc_UpdateDialogLater"), null, highlights) == true;
        }

        private static bool? Show(string title, string message, UpdateDialogKind kind,
                                  string primaryText, string secondaryText, string subtitle = null,
                                  IEnumerable<ReleaseHighlight> highlights = null)
        {
            Application app = Application.Current;
            if (app != null && !app.Dispatcher.CheckAccess())
            {
                return app.Dispatcher.Invoke(new Func<bool?>(delegate
                {
                    return ShowCore(title, message, kind, primaryText, secondaryText, subtitle, highlights);
                }));
            }
            return ShowCore(title, message, kind, primaryText, secondaryText, subtitle, highlights);
        }

        private static bool? ShowCore(string title, string message, UpdateDialogKind kind,
                                      string primaryText, string secondaryText, string subtitle,
                                      IEnumerable<ReleaseHighlight> highlights = null)
        {
            Window owner = null;
            Application app = Application.Current;
            if (app != null)
            {
                foreach (Window candidate in app.Windows)
                {
                    if (candidate.IsVisible && candidate.IsActive)
                    {
                        owner = candidate;
                        break;
                    }
                }
            }
            var dialog = new UpdateDialogWindow(title, message, kind, primaryText, secondaryText, subtitle, highlights);
            if (owner != null && !ReferenceEquals(owner, dialog))
            {
                dialog.Owner = owner;
                dialog.WindowStartupLocation = WindowStartupLocation.CenterOwner;
            }
            return dialog.ShowDialog();
        }
    }
}
