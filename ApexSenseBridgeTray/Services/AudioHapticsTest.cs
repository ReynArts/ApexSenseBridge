using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Media;
using System.Text;
using ApexSenseBridge.Common;
using ApexSenseBridgeTray.Models;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class AudioHapticsTest : IDisposable
    {
        internal const int SampleRate = 48000;
        internal const int BeatMilliseconds = 1200;
        internal const int BeatOffsetMilliseconds = 400;
        private const int LongestSeconds = 60;

        private readonly EngineSessionManager manager;
        private SoundPlayer player;
        private Process engine;
        private bool throughSession;
        private DateTime startedUtc;

        internal AudioHapticsTest(EngineSessionManager manager)
        {
            this.manager = manager;
        }

        internal bool Running { get; private set; }

        internal string Start(TraySettings settings)
        {
            Stop(settings);
            settings.NormalizeAudioHaptics();
            var processId = Process.GetCurrentProcess().Id;
            try
            {
                if (manager != null && manager.IsSessionActive)
                {
                    if (!manager.BeginAudioHapticsTest((uint)processId, settings)) return "Loc_AudioHapticsTestFailed";
                    throughSession = true;
                }
                else
                {
                    if (ControllerTestService.IsBridgeSessionActive()) return "Loc_ErrExternalSessionActive";
                    var path = InstallLocator.ResolveEngine();
                    if (string.IsNullOrWhiteSpace(path) || !File.Exists(path)) return "Loc_AudioHapticsTestFailed";
                    engine = Process.Start(new ProcessStartInfo(path, BuildArguments(settings, processId,
                        ControllerSelection.DeviceIndexArgument(settings.SelectedControllerKey)))
                    {
                        CreateNoWindow = true,
                        UseShellExecute = false,
                        RedirectStandardInput = true,
                        WorkingDirectory = Path.GetDirectoryName(path)
                    });
                    if (engine == null) return "Loc_AudioHapticsTestFailed";
                    engine.StandardInput.AutoFlush = true;
                }
                player = new SoundPlayer(new MemoryStream(BuildSound()));
                player.PlayLooping();
                startedUtc = DateTime.UtcNow;
                Running = true;
                return null;
            }
            catch (Exception exception) when (!(exception is OutOfMemoryException))
            {
                Release(settings);
                return "Loc_AudioHapticsTestFailed";
            }
        }

        internal void Update(TraySettings settings)
        {
            if (!Running) return;
            startedUtc = DateTime.UtcNow;
            if (engine == null) return;
            try { engine.StandardInput.WriteLine(BuildValues(settings)); }
            catch (IOException) { }
            catch (InvalidOperationException) { }
        }

        internal string Poll(TraySettings settings)
        {
            if (!Running) return null;
            if (engine != null && engine.HasExited || throughSession && !manager.IsSessionActive)
            {
                Stop(settings);
                return "Loc_AudioHapticsTestFailed";
            }
            if (DateTime.UtcNow - startedUtc > TimeSpan.FromSeconds(LongestSeconds) ||
                engine != null && manager != null && (manager.IsSessionActive || manager.IsBusy)) Stop(settings);
            return null;
        }

        internal void Stop(TraySettings settings)
        {
            Running = false;
            Release(settings);
        }

        private void Release(TraySettings settings)
        {
            if (player != null)
            {
                player.Stop();
                player.Dispose();
                player = null;
            }
            if (engine != null)
            {
                var finished = engine;
                engine = null;
                try { finished.StandardInput.Close(); }
                catch (IOException) { }
                catch (InvalidOperationException) { }
                finished.Dispose();
            }
            if (throughSession)
            {
                throughSession = false;
                manager.EndAudioHapticsTest(settings);
            }
        }

        public void Dispose() { Stop(null); }

        internal static string BuildValues(TraySettings settings)
        {
            return string.Format(CultureInfo.InvariantCulture, "{0} {1}",
                settings.AudioHapticsDelayMs, settings.AudioHapticsStrengthPercent);
        }

        internal static string BuildArguments(TraySettings settings, int processId, string deviceArgument)
        {
            var calibration = settings.GetControllerCalibration("apex6");
            var vibration = Math.Min(calibration != null ? calibration.VibrationStrengthPercent : 100,
                settings.MaxVibrationPercent("apex6"));
            return string.Format(CultureInfo.InvariantCulture,
                "test-audio-haptics{0} --pid {1} --delay {2} --strength {3} --vibration-strength {4} --apex6-rate {5}",
                deviceArgument, processId, settings.AudioHapticsDelayMs, settings.AudioHapticsStrengthPercent,
                Math.Max(0, vibration), settings.Apex6Rate2kHz ? 2000 : 1000);
        }

        internal static byte[] BuildSound()
        {
            const int channels = 2;
            int frames = SampleRate * BeatMilliseconds / 1000;
            int start = SampleRate * BeatOffsetMilliseconds / 1000;
            int size = frames * channels * 2;
            using (var stream = new MemoryStream(44 + size))
            using (var writer = new BinaryWriter(stream))
            {
                writer.Write(Encoding.ASCII.GetBytes("RIFF"));
                writer.Write(36 + size);
                writer.Write(Encoding.ASCII.GetBytes("WAVEfmt "));
                writer.Write(16);
                writer.Write((short)1);
                writer.Write((short)channels);
                writer.Write(SampleRate);
                writer.Write(SampleRate * channels * 2);
                writer.Write((short)(channels * 2));
                writer.Write((short)16);
                writer.Write(Encoding.ASCII.GetBytes("data"));
                writer.Write(size);
                uint seed = 1;
                double low = 0;
                for (int frame = 0; frame < frames; frame++)
                {
                    double value = 0;
                    if (frame >= start)
                    {
                        double time = (frame - start) / (double)SampleRate;
                        seed = unchecked(seed * 1664525u + 1013904223u);
                        double noise = ((seed >> 16) & 0xFFFF) / 32768.0 - 1.0;
                        low += 0.25 * (noise - low);
                        double phase = 55 * time + 2.7 * (1 - Math.Exp(-time / 0.03));
                        value = 0.9 * low * Math.Exp(-time / 0.12) + 0.35 * noise * Math.Exp(-time / 0.015) +
                            0.5 * Math.Sin(2 * Math.PI * phase) * Math.Exp(-time / 0.12);
                    }
                    var sample = (short)(Math.Max(-0.95, Math.Min(0.95, value * 0.8)) * 32767);
                    for (int channel = 0; channel < channels; channel++) writer.Write(sample);
                }
                writer.Flush();
                return stream.ToArray();
            }
        }
    }
}
