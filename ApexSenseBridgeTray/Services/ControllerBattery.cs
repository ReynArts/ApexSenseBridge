using ApexSenseBridge.Common;
using System.Globalization;
using System.Text.RegularExpressions;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class ControllerBattery
    {
        private const uint SessionCharging = 0x100;
        private const uint SessionKnown = 0x200;

        public int Percent { get; private set; }
        public bool Charging { get; private set; }

        internal static ControllerBattery FromIdentity(string output)
        {
            var level = Regex.Match(output ?? string.Empty,
                @"^Battery level: \d+ \((\d{1,3})%\)( \(charging\))?\s*$", RegexOptions.Multiline);
            if (!level.Success) return null;
            int percent = int.Parse(level.Groups[1].Value, CultureInfo.InvariantCulture);
            if (percent > 100) return null;
            bool powered = level.Groups[2].Success ||
                Regex.IsMatch(output, @"^Connection: wired\b", RegexOptions.Multiline);
            return new ControllerBattery { Percent = percent, Charging = powered && percent < 100 };
        }

        internal static ControllerBattery FromSessionState(uint state)
        {
            int percent = (int)(state & 0xFF);
            if ((state & SessionKnown) == 0 || percent > 100) return null;
            return new ControllerBattery { Percent = percent, Charging = (state & SessionCharging) != 0 };
        }

        internal static ControllerBattery ReadSession(BridgeSession.SessionInfo session)
        {
            if (session == null || session.Phase != SessionPhase.Ready || session.ControllerLost) return null;
            using (var client = SessionTuningClient.Open(session.Token))
            {
                return client == null ? null : FromSessionState(client.ReadBatteryState());
            }
        }

        internal static bool Same(ControllerBattery left, ControllerBattery right)
        {
            if (left == null || right == null) return left == right;
            return left.Percent == right.Percent && left.Charging == right.Charging;
        }
    }
}
