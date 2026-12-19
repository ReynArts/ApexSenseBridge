using System;
using System.IO;

namespace ApexSenseBridgeTray.Common
{
    internal static class TriggerStudioPaths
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

        public static string EventLogPath
        {
            get { return Path.Combine(DataDirectory, "logs", "trigger_events.jsonl"); }
        }

        public static string ProfilesPath
        {
            get { return Path.Combine(DataDirectory, "trigger_profiles.ini"); }
        }

        public static string PreviewProfilePath
        {
            get { return Path.Combine(DataDirectory, "trigger_preview.ini"); }
        }

        public static string PlaybackStopPath
        {
            get { return Path.Combine(DataDirectory, "trigger_playback.stop"); }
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
    }
}
