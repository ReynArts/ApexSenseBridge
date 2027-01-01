using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Services;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace ApexSenseBridgeTray
{
    public partial class TriggerEffectStudioWindow
    {
        private readonly string presetFile = Path.Combine(TriggerStudioPaths.DataDirectory, "trigger_presets.json");
        private List<UserTriggerPreset> userPresets = new List<UserTriggerPreset>();
        private bool presetLoadFailed;
        private enum PresetAction { Create, Edit, Delete }
        private PresetAction presetAction;
        private UserTriggerPreset factoryDraft;

        private UserTriggerPreset ReadPresetCard()
        {
            var preset = TriggerEditorPresets.Find(selectedPresetCardId);
            return new UserTriggerPreset
            {
                BaseId = selectedPresetCardId, Strength = presetPendingStrength,
                NormalizedPower = preset.IsBand && normalizedModePower,
                Rate = presetPendingFrequency, StartRaw = preset.IsWeapon ? (int)PresetStart.Value : 0,
                ModeStart = preset.IsWeapon ? (int?)null : (int)PresetStart.Value,
                FrequencyHz = preset.IsBand ? (int?)SliderPresetFrequency.Value : null
            };
        }

        private UserTriggerPreset PersonalSelection
        {
            get { return TabPersonal.IsChecked == true ? PersonalList.SelectedItem as UserTriggerPreset : null; }
        }

        private static string Label(string key, params object[] args)
        {
            return LocalizationManager.Format("Loc_Palette" + key, args);
        }

        private void LoadUserPresets()
        {
            PresetFrame.MaxHeight = Math.Min(692, SystemParameters.WorkArea.Height - 36);
            try { userPresets = TriggerPresetLibrary.Load(presetFile); presetLoadFailed = false; }
            catch { presetLoadFailed = true; }
            RefreshPersonalList(null);
        }

        private void RefreshPersonalList(UserTriggerPreset selected)
        {
            TabPersonal.Content = Label("Mine", userPresets.Count);
            PersonalList.ItemsSource = userPresets;
            PersonalList.SelectedItem = selected ?? userPresets.FirstOrDefault();
            if (PersonalList.SelectedItem != null) PersonalList.ScrollIntoView(PersonalList.SelectedItem);
            NoPersonal.Visibility = userPresets.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
            UpdatePaletteActions();
        }

        private void OnPaletteTab(object sender, RoutedEventArgs e)
        {
            if (PersonalPanel == null) return;
            StopPresetPreview();
            var mine = TabPersonal.IsChecked == true;
            FactoryPanel.Visibility = mine ? Visibility.Collapsed : Visibility.Visible;
            PersonalPanel.Visibility = mine ? Visibility.Visible : Visibility.Collapsed;
            PaletteScroll.ScrollToTop();
            if (mine)
            {
                factoryDraft = ReadPresetCard();
                OnPersonalSelection(null, null);
            }
            else
            {
                if (factoryDraft != null) selectedPresetCardId = factoryDraft.BaseId;
                SyncPresetControls(TriggerEditorPresets.Find(selectedPresetCardId), factoryDraft);
                UpdatePresetCardSelectionStyles();
                UpdatePaletteActions();
            }
        }

        private void OnPersonalSelection(object sender, SelectionChangedEventArgs e)
        {
            if (TabPersonal.IsChecked != true) return;
            StopPresetPreview();
            var saved = PersonalSelection;
            if (saved != null && saved.Pattern == null)
            {
                selectedPresetCardId = saved.BaseId;
                SyncPresetControls(TriggerEditorPresets.Find(saved.BaseId), saved);
            }
            UpdatePaletteActions();
        }

        private void UpdatePaletteActions()
        {
            if (BtnPresetApply == null || PersonalList == null) return;
            var mine = TabPersonal.IsChecked == true;
            var saved = PersonalSelection;
            var pattern = saved == null ? null : saved.Pattern;
            var preset = TriggerEditorPresets.Find(selectedPresetCardId);
            bool selected = !mine || saved != null;
            bool allowed = pattern != null ? (pattern.Rhythm == null && pattern.Bands.Count == 0) || SupportsVibrationSegments :
                preset != null && (preset.IsWeapon || preset.Kind == TriggerEditorPresetKind.Snap || SupportsVibrationSegments);
            bool active = CanAddTriggerPreset && selected && allowed;
            bool full = pattern?.VibrationOnly == true && modeBands.Count >= 16;
            BtnNewPreset.IsEnabled = CanAddTriggerPreset && !presetLoadFailed;
            BtnDesign.IsEnabled = BtnNewPreset.IsEnabled;
            if (sequence != null) UpdateRhythmActions();
            UserActions.Visibility = saved != null ? Visibility.Visible : Visibility.Collapsed;
            UserActions.IsEnabled = !Busy;
            PresetSettings.Visibility = selected ? Visibility.Visible : Visibility.Collapsed;
            PresetTuning.Visibility = pattern == null ? Visibility.Visible : Visibility.Collapsed;
            PatternHint.Visibility = pattern != null ? Visibility.Visible : Visibility.Collapsed;
            PatternHint.Text = Label(pattern != null && pattern.VibrationOnly ? "RhythmHint" : "PatternHint");
            SelectedPresetLabel.Text = saved != null ? saved.Name : LocalizationManager.Get(preset.NameKey);
            BtnPresetListen.Content = Label(presetPreviewRunning ? "Stop" : "Preview");
            BtnPresetListen.IsEnabled = active || presetPreviewRunning;
            BtnPresetApply.Content = Label(pattern == null ? "Add" : "Apply");
            BtnPresetApply.IsEnabled = active && !full;
            PresetStatus.Text = presetLoadFailed ? Label("LoadFailed") :
                !selected ? Label("EmptyAction") : !allowed ? LocalizationManager.Get("Loc_TriggerStudioPresetNeedsFeedback") :
                full ? Label("BandLimit") : Label(mine ? "PersonalHint" : "FactoryHint");
        }

        private void OnListenPreset(object sender, RoutedEventArgs e)
        {
            if (presetPreviewRunning) { StopPresetPreview(); return; }
            if (!BtnPresetListen.IsEnabled || !CanAddTriggerPreset) return;
            var saved = PersonalSelection;
            if (saved != null && saved.Pattern != null)
                _ = PreviewPresetOnGamepadAsync(null, saved);
            else
                _ = PreviewPresetOnGamepadAsync(TriggerEditorPresets.Find(selectedPresetCardId));
        }

        private void OnPersonalDoubleClick(object sender, MouseButtonEventArgs e)
        {
            var row = ItemsControl.ContainerFromElement(PersonalList, e.OriginalSource as DependencyObject);
            if (row is ListBoxItem && PersonalSelection != null && PersonalSelection.Pattern == null)
                OnApplyPreset(sender, e);
        }

        private void OnApplyPreset(object sender, RoutedEventArgs e)
        {
            if (!BtnPresetApply.IsEnabled || !CanAddTriggerPreset) return;
            StopPresetPreview();
            var saved = PersonalSelection;
            if (saved == null || saved.Pattern == null)
            {
                AddTriggerPreset(selectedPresetCardId, null);
                PresetStatus.Text = TxtEditorStatus.Text;
                return;
            }
            PopulateEditor(saved.Pattern.ApplyTo(ReadEditorProfile()));
            editorDirty = true;
            UpdateEditorEnabledState();
            SetEditorStatus(Label("Applied", saved.Name));
        }

        private void OnNewPreset(object sender, RoutedEventArgs e) { OpenPresetForm(PresetAction.Create); }
        private void OnEditPreset(object sender, RoutedEventArgs e)
        {
            if (PersonalSelection?.Pattern?.VibrationOnly == true) OpenRhythm(PersonalSelection);
            else OpenPresetForm(PresetAction.Edit);
        }
        private void OnDeletePreset(object sender, RoutedEventArgs e) { OpenPresetForm(PresetAction.Delete); }

        private void OpenPresetForm(PresetAction action)
        {
            if (!CanAddTriggerPreset || presetLoadFailed) return;
            var saved = PersonalSelection;
            if (action != PresetAction.Create && saved == null) return;
            StopPresetPreview();
            presetAction = action;
            bool creating = action == PresetAction.Create;
            bool deleting = action == PresetAction.Delete;
            FormTitle.Text = Label(creating ? "CreateTitle" : deleting ? "DeleteTitle" : "EditTitle");
            SaveChoice.Visibility = creating ? Visibility.Visible : Visibility.Collapsed;
            ReplacePattern.IsChecked = false;
            ReplacePattern.Visibility = action == PresetAction.Edit && saved.Pattern != null
                ? Visibility.Visible : Visibility.Collapsed;
            SaveCard.IsEnabled = TabFactory.IsChecked == true || (saved != null && saved.Pattern == null);
            SavePattern.IsChecked = !SaveCard.IsEnabled;
            SaveCard.IsChecked = SaveCard.IsEnabled;
            PresetName.Text = creating ? "" : saved.Name;
            PresetName.Visibility = deleting ? Visibility.Collapsed : Visibility.Visible;
            BtnConfirmPreset.Content = Label(deleting ? "Delete" : "Save");
            PresetForm.Visibility = Visibility.Visible;
            OnSaveChoice(null, null);
            if (deleting) BtnConfirmPreset.Focus();
            else { PresetName.Focus(); PresetName.SelectAll(); }
        }

        private void OnSaveChoice(object sender, RoutedEventArgs e)
        {
            if (PresetForm == null || PresetForm.Visibility != Visibility.Visible) return;
            bool deleting = presetAction == PresetAction.Delete;
            var saved = PersonalSelection;
            FormHint.Text = deleting ? Label("DeleteHint", saved.Name) :
                presetAction == PresetAction.Edit && saved.Pattern != null ? Label("RenameHint") :
                SavePattern.IsChecked == true ? Label("FullHint") :
                Label("SingleHint", LocalizationManager.Get(TriggerEditorPresets.Find(selectedPresetCardId).NameKey));
            var name = PresetName.Text.Trim();
            bool duplicate = userPresets.Any(item =>
                (presetAction == PresetAction.Create || item != saved) &&
                string.Equals(item.Name, name, StringComparison.OrdinalIgnoreCase));
            FormError.Text = duplicate ? Label("Duplicate") : "";
            BtnConfirmPreset.IsEnabled = deleting || (name.Length > 0 && !duplicate);
        }

        private void OnFormKey(object sender, KeyEventArgs e)
        {
            if (e.Key == Key.Escape) OnCancelPreset(null, null);
            else if (e.Key == Key.Enter && presetAction != PresetAction.Delete) OnConfirmPreset(null, null);
            else return;
            e.Handled = true;
        }

        private void OnCancelPreset(object sender, RoutedEventArgs e)
        {
            PresetForm.Visibility = Visibility.Collapsed;
        }

        private void OnConfirmPreset(object sender, RoutedEventArgs e)
        {
            if (!BtnConfirmPreset.IsEnabled || !CanAddTriggerPreset || presetLoadFailed) return;
            var current = PersonalSelection;
            var next = userPresets.ToList();
            UserTriggerPreset result = null;
            if (presetAction == PresetAction.Delete) next.Remove(current);
            else
            {
                bool editing = presetAction == PresetAction.Edit;
                bool capture = editing ? ReplacePattern.IsChecked == true : SavePattern.IsChecked == true;
                var pattern = capture ? TriggerPattern.Capture(ReadEditorProfile()) : editing ? current.Pattern : null;
                result = pattern == null ? ReadPresetCard() : new UserTriggerPreset { Pattern = pattern };
                result.Name = PresetName.Text.Trim();
                if (!result.IsValid()) { FormError.Text = Label("Invalid"); return; }
                if (presetAction == PresetAction.Edit) next[next.IndexOf(current)] = result;
                else next.Insert(0, result);
            }
            try { TriggerPresetLibrary.Save(presetFile, next); }
            catch (Exception ex) { FormError.Text = ex.Message; return; }
            userPresets = next;
            PresetForm.Visibility = Visibility.Collapsed;
            RefreshPersonalList(result);
            TabPersonal.IsChecked = true;
            PresetStatus.Text = result == null ? Label("Deleted") : Label("Saved", result.Name);
        }
    }
}
