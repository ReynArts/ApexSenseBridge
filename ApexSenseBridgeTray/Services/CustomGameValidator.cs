using ApexSenseBridgeTray.Models;
using System;
using System.IO;

namespace ApexSenseBridgeTray.Services
{
    internal static class CustomGameValidator
    {
        internal static string FindError(
            string previousTitle,
            string title,
            string executable,
            TraySettings settings,
            CloudGameListService gameListService,
            ExecutableLearningService learningService)
        {
            var previousKey = CloudGameListService.Normalize(previousTitle);
            var key = CloudGameListService.Normalize(title);
            SupportedGame known;
            if (key.Length == 0) return "Loc_CustomGameTitleRequired";
            if (key != previousKey && gameListService.TryFindConfiguredGame(key, out known))
                return "Loc_CustomGameDuplicateName";

            var path = TraySettings.NormalizeExecutable(executable);
            if (path == null) return "Loc_CustomGameExecutableRequired";
            if (settings.IsExecutableUsedByOther(path, previousKey)) return "Loc_CustomGameDuplicateExecutable";
            if (string.Equals(path, settings.GetGameExecutable(previousKey), StringComparison.OrdinalIgnoreCase)) return null;

            if (!File.Exists(path)) return "Loc_CustomGameExecutableRequired";
            if (ProcessMonitorService.IsSystemOrIgnoredProcess(Path.GetFileName(path)))
                return "Loc_CustomGameExecutableRefused";
            if (gameListService.TryFindByExecutable(path, out known) ||
                (learningService != null && learningService.TryResolve(path, gameListService, out known)))
                return "Loc_CustomGameDuplicateExecutable";
            return null;
        }
    }
}
