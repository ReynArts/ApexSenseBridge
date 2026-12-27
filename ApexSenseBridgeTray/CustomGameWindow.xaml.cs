using ApexSenseBridgeTray.Common;
using Microsoft.Win32;
using System;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public partial class CustomGameWindow : Window
    {
        private readonly GamepadNavigationService gamepadNav;
        private readonly Func<string, string, string> findError;
        private bool removeArmed;

        public string GameTitle => TxtTitle.Text.Trim();
        public string ExecutablePath { get; private set; }
        public bool RemoveRequested { get; private set; }

        public CustomGameWindow(string title, string executable, Func<string, string, string> findError)
        {
            InitializeComponent();
            this.findError = findError;
            bool editing = title != null;
            if (editing)
            {
                SetResourceReference(TitleProperty, "Loc_CustomGameEdit");
                TxtHeader.SetResourceReference(TextBlock.TextProperty, "Loc_CustomGameEdit");
            }
            BtnRemove.Visibility = editing ? Visibility.Visible : Visibility.Collapsed;
            TxtTitle.Text = title ?? string.Empty;
            SetExecutable(executable);
            TxtTitle.TextChanged += (sender, args) => ShowMessage(null);

            gamepadNav = new GamepadNavigationService(this);
            gamepadNav.UpPressed += () => MoveFocus(-1);
            gamepadNav.LeftPressed += () => MoveFocus(-1);
            gamepadNav.DownPressed += () => MoveFocus(1);
            gamepadNav.RightPressed += () => MoveFocus(1);
            gamepadNav.ActionPressed += OnGamepadAction;
            gamepadNav.DirectionNavigated += direction => { };
            PreviewKeyDown += OnPreviewKeyDown;
            Loaded += (sender, args) =>
            {
                TxtTitle.Focus();
                TxtTitle.SelectAll();
            };
        }

        private Control[] GetFocusStops()
        {
            return new Control[] { TxtTitle, BtnBrowse, BtnRemove, BtnCancel, BtnSave }
                .Where(control => control.Visibility == Visibility.Visible).ToArray();
        }

        private void MoveFocus(int delta)
        {
            var stops = GetFocusStops();
            int index = Array.IndexOf(stops, Keyboard.FocusedElement as Control);
            stops[index < 0 ? 0 : Math.Max(0, Math.Min(stops.Length - 1, index + delta))].Focus();
        }

        private void OnGamepadAction(GamepadButtonAction action)
        {
            if (action == GamepadButtonAction.Back) DialogResult = false;
            else if (action == GamepadButtonAction.Select)
            {
                var button = Keyboard.FocusedElement as Button;
                if (button != null) button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                else
                {
                    TxtTitle.Focus();
                    VirtualKeyboardService.Show();
                }
            }
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            bool inTitle = TxtTitle.IsKeyboardFocused;
            if (e.Key == Key.Escape) DialogResult = false;
            else if (e.Key == Key.Up || (e.Key == Key.Left && !inTitle)) MoveFocus(-1);
            else if (e.Key == Key.Down || (e.Key == Key.Right && !inTitle)) MoveFocus(1);
            else return;
            e.Handled = true;
        }

        private void SetExecutable(string path)
        {
            ExecutablePath = path ?? string.Empty;
            if (ExecutablePath.Length > 0) TxtExecutable.Text = ExecutablePath;
            else TxtExecutable.SetResourceReference(TextBlock.TextProperty, "Loc_CustomGameNoExecutable");
        }

        private void ShowMessage(string message)
        {
            removeArmed = false;
            TxtMessage.Text = message ?? string.Empty;
            TxtMessage.Visibility = message != null ? Visibility.Visible : Visibility.Collapsed;
        }

        private void OnBrowseClick(object sender, RoutedEventArgs e)
        {
            var picker = new OpenFileDialog { Filter = "Programs (*.exe)|*.exe", CheckFileExists = true, Multiselect = false };
            if (picker.ShowDialog(this) != true) return;
            SetExecutable(picker.FileName);
            if (GameTitle.Length == 0) TxtTitle.Text = Path.GetFileNameWithoutExtension(picker.FileName);
            ShowMessage(null);
        }

        private void OnSaveClick(object sender, RoutedEventArgs e)
        {
            string error = findError(GameTitle, ExecutablePath);
            if (error == null) DialogResult = true;
            else ShowMessage(LocalizationManager.Get(error));
        }

        private void OnRemoveClick(object sender, RoutedEventArgs e)
        {
            if (removeArmed)
            {
                RemoveRequested = true;
                DialogResult = true;
                return;
            }
            ShowMessage(LocalizationManager.Get("Loc_CustomGameDeleteConfirm"));
            removeArmed = true;
        }

        private void OnCancelClick(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
        }

        private void OnWindowDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            try { DragMove(); } catch (InvalidOperationException) { }
        }

        protected override void OnClosed(EventArgs e)
        {
            gamepadNav.Dispose();
            base.OnClosed(e);
        }
    }
}
