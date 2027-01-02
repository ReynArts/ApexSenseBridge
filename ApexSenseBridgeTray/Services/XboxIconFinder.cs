using System;
using System.Collections.Generic;
using System.IO;
using System.Web.Script.Serialization;
using ApexSenseBridgeTray.Common;
using ApexSenseBridgeTray.Models;

namespace ApexSenseBridgeTray.Services
{
    // Xbox button icons in games that keep using the virtual DualSense: the "xbox-icons" command of
    // the engine, started by --xbox-icons. Its keys and its language are in a file that it reads
    // again as soon as it changes, so a new choice works in the running game.
    internal static class XboxIconFinder
    {
        // Engines built without the command come without its list of games.
        internal static bool IsAvailable
        {
            get { return File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "xbox_icon_games.json")); }
        }

        private static string SettingsFilePath
        {
            get
            {
                return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                                    "ApexSenseBridge", "xbox-icons", "settings.json");
            }
        }

        internal static void SaveSettings(TraySettings settings, string language)
        {
            if (!IsAvailable || settings == null || !settings.XboxIcons) return;
            try
            {
                var json = BuildSettings(settings, language);
                var path = SettingsFilePath;
                if (File.Exists(path) && File.ReadAllText(path) == json) return;
                Directory.CreateDirectory(Path.GetDirectoryName(path));
                File.WriteAllText(path, json);
            }
            catch (Exception ex)
            {
                AppLog.WriteLine("tray_bridge.log", "The settings of the Xbox icon finder could not be saved: " + ex.Message);
            }
        }

        internal static string BuildSettings(TraySettings settings, string language)
        {
            return new JavaScriptSerializer().Serialize(new Dictionary<string, object>
            {
                { "language", language },
                { "search", Describe(settings.XboxIconsSearchKeys) },
                { "original", Describe(settings.XboxIconsOriginalKeys) }
            });
        }

        private static Dictionary<string, object> Describe(KeyCombination keys)
        {
            return new Dictionary<string, object>
            {
                { "key", keys.Key }, { "ctrl", keys.Ctrl }, { "shift", keys.Shift }, { "alt", keys.Alt },
                { "name", keys.ToString() }
            };
        }
    }
}
