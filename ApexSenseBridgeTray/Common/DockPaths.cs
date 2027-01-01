using System;
using System.IO;

namespace ApexSenseBridgeTray.Common
{
    internal static class DockPaths
    {
        public static string DataDirectory
        {
            get
            {
                return Path.Combine(
                    Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                    "ApexSenseBridge");
            }
        }

        // Shared with the engine/helper (src/flydigi/DockPresets.cpp).
        public static string DockPresetsPath
        {
            get { return Path.Combine(DataDirectory, "dock_presets.bin"); }
        }

        public static string DockEditorPausePath
        {
            get { return Path.Combine(DataDirectory, "dock_profile_sync.editor_pause"); }
        }

        // Written after a successful "Show on dock" preview; the helper/engine
        // reads it when the editor closes so it can skip a redundant re-upload
        // that would restart an animated preset.
        public static string DockEditorPreviewPath
        {
            get { return Path.Combine(DataDirectory, "dock_profile_sync.editor_preview"); }
        }
    }
}
