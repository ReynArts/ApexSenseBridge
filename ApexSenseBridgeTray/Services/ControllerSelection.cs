using System.Globalization;

namespace ApexSenseBridgeTray.Services
{
    internal static class ControllerSelection
    {
        internal static string DeviceIndexArgument(string selectedKey)
        {
            return DeviceIndexArgument(selectedKey, ControllerDetectionService.ReadCandidate);
        }

        internal static string DeviceIndexArgument(string selectedKey, ControllerDetectionService.CandidateReader reader)
        {
            int index = FindAmongSeveral(selectedKey, reader);
            return index < 0 ? string.Empty : " " + index.ToString(CultureInfo.InvariantCulture);
        }

        internal static string DevicePathArgument(string selectedKey)
        {
            return DevicePathArgument(selectedKey, ControllerDetectionService.ReadCandidate);
        }

        internal static string DevicePathArgument(string selectedKey, ControllerDetectionService.CandidateReader reader)
        {
            return FindAmongSeveral(selectedKey, reader) < 0 ? string.Empty : ExplicitDeviceArgument(selectedKey);
        }

        internal static string ExplicitDeviceArgument(string selectedKey)
        {
            return " --device-path \"" + selectedKey.Replace("\"", string.Empty) + "\"";
        }

        private static int FindAmongSeveral(string selectedKey, ControllerDetectionService.CandidateReader reader)
        {
            if (string.IsNullOrEmpty(selectedKey)) return -1;
            string candidate;
            if (reader(out candidate) != ControllerDetectionService.Ambiguous) return -1;
            var fingerprints = ControllerDetectionService.SplitCandidates(candidate);
            for (int i = 0; i < fingerprints.Length; i++)
                if (string.Equals(ControllerDetectionService.KeyOf(fingerprints[i]), selectedKey, System.StringComparison.Ordinal))
                    return i;
            return -1;
        }
    }
}
