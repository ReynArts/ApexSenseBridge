using ApexSenseBridgeTray.Common;
using Microsoft.Win32;
using System;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public partial class CustomGameWindow : Window
    {
        public const int TitleMaxLength = 100;

        public string GameTitle { get; private set; }
        public string ExecutablePath { get; private set; }

        /// <summary>
        /// Returns a localized validation message for the entered title / executable
        /// pair, or null when the values are acceptable.
        /// </summary>
        public Func<string, string, string> Validator { get; set; }

        public CustomGameWindow()
        {
            InitializeComponent();
            GameTitle = string.Empty;
            ExecutablePath = string.Empty;
            Loaded += (sender, args) =>
            {
                TxtTitle.Focus();
                TxtTitle.SelectAll();
            };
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

        private void OnAddClick(object sender, RoutedEventArgs e)
        {
            string title = (TxtTitle.Text ?? string.Empty).Trim();
            string path = (TxtExecutable.Text ?? string.Empty).Trim();
            string error = Validator != null ? Validator(title, path) : null;
            if (!string.IsNullOrEmpty(error))
            {
                TxtError.Text = error;
                TxtError.Visibility = Visibility.Visible;
                return;
            }

            GameTitle = title;
            ExecutablePath = path;
            DialogResult = true;
        }

        private void OnBrowseClick(object sender, RoutedEventArgs e)
        {
            var picker = new OpenFileDialog
            {
                Title = LocalizationManager.Get("Loc_CustomGameExecutableLabel"),
                Filter = "Programs (*.exe)|*.exe",
                CheckFileExists = true,
                Multiselect = false
            };
            if (picker.ShowDialog(this) != true) return;

            string path = picker.FileName ?? string.Empty;
            TxtExecutable.Text = path;
            if (string.IsNullOrWhiteSpace(TxtTitle.Text))
            {
                string suggested = SuggestTitleFromExecutable(path);
                if (!string.IsNullOrWhiteSpace(suggested)) TxtTitle.Text = suggested;
            }
        }

        private static string SuggestTitleFromExecutable(string executablePath)
        {
            string fallback = Path.GetFileNameWithoutExtension(executablePath ?? string.Empty);
            string candidate = string.Empty;
            try
            {
                var info = FileVersionInfo.GetVersionInfo(executablePath);
                candidate = (info.ProductName ?? string.Empty).Trim();
                if (candidate.Length == 0) candidate = (info.FileDescription ?? string.Empty).Trim();
            }
            catch
            {
                candidate = string.Empty;
            }
            if (candidate.Length == 0) candidate = fallback ?? string.Empty;
            candidate = candidate.Trim();
            if (candidate.Length > TitleMaxLength) candidate = candidate.Substring(0, TitleMaxLength).Trim();
            return candidate;
        }

        private void OnInputChanged(object sender, TextChangedEventArgs e)
        {
            if (TxtError != null && TxtError.Visibility == Visibility.Visible)
            {
                TxtError.Text = string.Empty;
                TxtError.Visibility = Visibility.Collapsed;
            }
        }

        private void OnPreviewKeyDown(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape)
            {
                e.Handled = true;
                DialogResult = false;
            }
        }
    }
}
