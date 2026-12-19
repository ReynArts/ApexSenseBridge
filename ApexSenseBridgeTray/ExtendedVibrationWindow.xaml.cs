using ApexSenseBridgeTray.Common;
using System;
using System.Windows;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public partial class ExtendedVibrationWindow : Window
    {
        private readonly GamepadNavigationService gamepadNav;

        public ExtendedVibrationWindow()
        {
            InitializeComponent();
            gamepadNav = new GamepadNavigationService(this);
            gamepadNav.LeftPressed += ToggleFocus;
            gamepadNav.RightPressed += ToggleFocus;
            gamepadNav.ActionPressed += OnGamepadAction;
            gamepadNav.DirectionNavigated += direction => { };
            Loaded += (sender, args) => BtnCancel.Focus();
        }

        private void ToggleFocus()
        {
            (Keyboard.FocusedElement == BtnCancel ? BtnContinue : BtnCancel).Focus();
        }

        private void OnGamepadAction(GamepadButtonAction action)
        {
            if (action == GamepadButtonAction.Back) DialogResult = false;
            else if (action == GamepadButtonAction.Select)
                DialogResult = Keyboard.FocusedElement == BtnContinue;
        }

        private void OnWindowDrag(object sender, MouseButtonEventArgs e)
        {
            if (e.LeftButton != MouseButtonState.Pressed) return;
            try { DragMove(); } catch (InvalidOperationException) { }
        }

        private void OnCancelClick(object sender, RoutedEventArgs e)
        {
            DialogResult = false;
        }

        private void OnContinueClick(object sender, RoutedEventArgs e)
        {
            DialogResult = true;
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape)
            {
                e.Handled = true;
                DialogResult = false;
                return;
            }
            if (e.Key != Key.Left && e.Key != Key.Right) return;
            ToggleFocus();
            e.Handled = true;
        }

        protected override void OnClosed(EventArgs e)
        {
            gamepadNav.Dispose();
            base.OnClosed(e);
        }
    }
}
