using ApexSenseBridgeTray.Models;
using System;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class StartupBridgeActivator : IDisposable
    {
        internal enum StepResult { Waiting, Started, Failed, Cancelled }

        private readonly TraySettings settings;
        private readonly Func<bool> sessionOccupied;
        private readonly Func<bool> controllerReady;
        private readonly Func<bool> startSession;
        private readonly Action failed;
        private readonly object timerGate = new object();
        private Timer timer;
        private int attempts;
        private int finished;

        public StartupBridgeActivator(TraySettings settings, Func<bool> sessionOccupied,
            Func<bool> controllerReady, Func<bool> startSession, Action failed)
        {
            this.settings = settings;
            this.sessionOccupied = sessionOccupied;
            this.controllerReady = controllerReady;
            this.startSession = startSession;
            this.failed = failed;
        }

        public void Start()
        {
            lock (timerGate)
            {
                if (timer != null || Volatile.Read(ref finished) != 0) return;
                timer = new Timer(OnTimer, null, 500, Timeout.Infinite);
            }
        }

        public void Dispose()
        {
            Interlocked.Exchange(ref finished, 1);
            lock (timerGate)
            {
                if (timer == null) return;
                timer.Dispose();
                timer = null;
            }
        }

        internal static int DelayAfter(int attempt)
        {
            return attempt <= 5 ? 2000 : attempt <= 17 ? 5000 : 15000;
        }

        internal StepResult Step()
        {
            if (Stopped()) return Finish(StepResult.Cancelled);
            if (sessionOccupied() || !controllerReady()) return StepResult.Waiting;
            if (Stopped()) return Finish(StepResult.Cancelled);
            if (sessionOccupied()) return StepResult.Waiting;

            bool started = false;
            settings.ForcedProfile = "standard";
            try { started = startSession(); }
            finally { if (!started) settings.ForcedProfile = "none"; }
            if (started) return Finish(StepResult.Started);
            if (Volatile.Read(ref finished) != 0) return StepResult.Cancelled;
            if (sessionOccupied()) return StepResult.Waiting;
            Finish(StepResult.Failed);
            if (failed != null) failed();
            return StepResult.Failed;
        }

        private bool Stopped()
        {
            return Volatile.Read(ref finished) != 0 || !settings.StartBridgeAtStartup ||
                   string.Equals(settings.ForcedProfile, "standard", StringComparison.OrdinalIgnoreCase);
        }

        private StepResult Finish(StepResult result)
        {
            Interlocked.Exchange(ref finished, 1);
            return result;
        }

        private void OnTimer(object state)
        {
            var result = StepResult.Waiting;
            try
            {
                result = Step();
            }
            catch (Exception ex)
            {
                Common.AppLog.WriteLine("tray_crash.log", "[StartupBridge] " + ex);
            }
            lock (timerGate)
            {
                if (timer == null) return;
                if (result == StepResult.Waiting && Volatile.Read(ref finished) == 0)
                {
                    timer.Change(DelayAfter(++attempts), Timeout.Infinite);
                    return;
                }
                timer.Dispose();
                timer = null;
            }
        }
    }
}
