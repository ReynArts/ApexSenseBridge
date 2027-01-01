using System;
using System.Collections.Generic;

namespace ApexSenseBridgeTray.Models
{
    public sealed class ManualFixLink
    {
        public string Label { get; set; }
        public string Url { get; set; }
        public Dictionary<string, string> Translations { get; set; }

        public ManualFixLink()
        {
            Label = string.Empty;
            Url = string.Empty;
            Translations = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        }
    }

    public sealed class ManualFixDetail
    {
        public string Note { get; set; }
        public ManualFixLink[] Links { get; set; }
        public string[] Tools { get; set; }
        public Dictionary<string, string> Translations { get; set; }

        public ManualFixDetail()
        {
            Note = string.Empty;
            Links = new ManualFixLink[0];
            Tools = new string[0];
            Translations = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        }
    }

    public class SupportedGame
    {
        public string Title { get; set; }
        public string Normalized { get; set; }
        public bool AdaptiveTriggers { get; set; }
        public bool HapticFeedback { get; set; }
        public bool AdaptiveTriggersManualFix { get; set; }
        public bool HapticFeedbackManualFix { get; set; }
        public bool RequiresManualFix
        {
            get { return AdaptiveTriggersManualFix || HapticFeedbackManualFix; }
        }
        public string ManualFixUrl { get; set; }
        public ManualFixDetail AdaptiveTriggersFix { get; set; }
        public ManualFixDetail HapticFeedbackFix { get; set; }
        public string Profile { get; set; }
        public string IconUrl { get; set; }
        public int SteamAppId { get; set; }
        public bool SteamAppIdVerified { get; set; }
        public string[] Executables { get; set; }
        public bool IsCustom { get; set; }
        public bool IsUncatalogued { get; set; }
        /// <summary>Date the game first entered the catalogue (UTC calendar date), when known.</summary>
        public DateTime? AddedAt { get; set; }

        public SupportedGame()
        {
            Title = string.Empty;
            Normalized = string.Empty;
            Profile = "standard";
            IconUrl = string.Empty;
            ManualFixUrl = string.Empty;
            Executables = new string[0];
        }

        public override string ToString()
        {
            return string.Format("{0} (Profile: {1})", Title, Profile);
        }
    }
}
