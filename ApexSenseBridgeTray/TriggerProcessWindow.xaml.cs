using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using Microsoft.Win32;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace ApexSenseBridgeTray
{
    internal partial class TriggerProcessWindow : Window
    {
        private readonly TriggerStudioProfiles source;
        private readonly TriggerStudioProfiles library;
        public string SourceGame { get; private set; }
        public string TargetGame { get { return TriggerStudioProfiles.ProcessName(Process.Text); } }
        private bool Importing { get { return library != null; } }

        public TriggerProcessWindow(TriggerStudioProfiles source, string game,
                                    TriggerStudioProfiles library = null)
        {
            this.source = source;
            this.library = library;
            InitializeComponent();
            WindowCorners.ApplyRounded(this);
            Title = LocalizationManager.Get(Importing ? "Loc_TriggerStudioImportDialogTitle" : "Loc_TriggerStudioExportDialogTitle");
            Hint.Text = LocalizationManager.Get(Importing ? "Loc_TriggerStudioImportHint" : "Loc_TriggerStudioExportHint");
            FieldLabel.Content = LocalizationManager.Get(Importing ? "Loc_TriggerStudioTarget" : "Loc_TriggerStudioFileProcess");
            ChooseSource.Visibility = Importing && source.Games.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
            ChooseTarget.Visibility = Importing && library.HasProfiles ? Visibility.Visible : Visibility.Collapsed;
            SelectSource(game);
            Loaded += (s, e) => { Process.Focus(); Process.SelectAll(); };
        }

        private void SelectSource(string game)
        {
            SourceGame = game;
            SourceInfo.Text = LocalizationManager.Format("Loc_TriggerStudioSource", game, source.ForGame(game).Count);
            Process.Text = game;
            OnChanged(null, null);
        }

        private void OnChooseSource(object sender, RoutedEventArgs e)
        {
            ShowGames(ChooseSource, source, SelectSource);
        }

        private void OnChooseTarget(object sender, RoutedEventArgs e)
        {
            ShowGames(ChooseTarget, library, game => Process.Text = game);
        }

        private static void ShowGames(Button button, TriggerStudioProfiles games, System.Action<string> select)
        {
            var menu = new ContextMenu { PlacementTarget = button,
                Placement = System.Windows.Controls.Primitives.PlacementMode.Bottom };
            foreach (var game in games.Games)
            {
                var item = new MenuItem { Header = new TextBlock { Text = game } };
                item.Click += (s, args) => select(game);
                menu.Items.Add(item);
            }
            menu.IsOpen = true;
        }

        private void OnBrowse(object sender, RoutedEventArgs e)
        {
            var picker = new OpenFileDialog { Filter = "EXE (*.exe)|*.exe", Title = LocalizationManager.Get("Loc_BrowseExecutable") };
            if (picker.ShowDialog(this) == true) Process.Text = picker.SafeFileName;
        }

        private void OnChanged(object sender, TextChangedEventArgs e)
        {
            if (Accept == null) return;
            var name = TargetGame;
            int existing = Importing && name != null ? library.ForGame(name).Count : 0;
            Result.Text = name == null ? LocalizationManager.Get("Loc_TriggerStudioInvalidProcess") :
                LocalizationManager.Format(existing > 0 ? "Loc_TriggerStudioReplaceWarning" :
                    Importing ? "Loc_TriggerStudioCreateGame" : "Loc_TriggerStudioExportAs", name, existing);
            Result.Foreground = name == null || existing > 0 ? Brushes.SandyBrown : Brushes.LightSkyBlue;
            Accept.Content = LocalizationManager.Get(existing > 0 ? "Loc_TriggerStudioReplace" :
                Importing ? "Loc_TriggerStudioImport" : "Loc_TriggerStudioContinue");
            Accept.IsEnabled = name != null;
            Accept.IsDefault = existing == 0;
        }

        private void OnAccept(object sender, RoutedEventArgs e)
        {
            if (TargetGame != null) DialogResult = true;
        }
    }
}
