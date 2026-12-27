using ApexSenseBridgeTray.Models;
using System;
using System.Threading;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class BridgeRequest
    {
        public string Title { get; set; }
        public string Profile { get; set; }
        public int ApexSlot { get; set; }
        public bool ModelChanged { get; set; }
    }

    internal sealed class BridgeControllerWaiter : IDisposable
    {
        internal enum StepResult { Idle, Waiting, Started, Failed, Cancelled }
        internal const int ModelChangeSteps = 10;
        internal delegate bool SessionStarter(BridgeRequest request, out int exitCode);

        private readonly TraySettings settings;
        private readonly Func<bool> sessionActive;
        private readonly Func<bool> sessionOccupied;
        private readonly Func<bool> controllerReady;
        private readonly SessionStarter startSession;
        private readonly Action changed;
        private readonly Action failed;
        private readonly object gate = new object();
        private readonly Timer timer;
        private BridgeRequest pending;
        private int attempts;
        private int steps;
        private bool disposed;

        public BridgeControllerWaiter(TraySettings settings, Func<bool> sessionActive, Func<bool> sessionOccupied,
            Func<bool> controllerReady, SessionStarter startSession, Action changed, Action failed)
        {
            this.settings = settings;
            this.sessionActive = sessionActive;
            this.sessionOccupied = sessionOccupied;
            this.controllerReady = controllerReady;
            this.startSession = startSession;
            this.changed = changed;
            this.failed = failed;
            timer = new Timer(OnTimer, null, Timeout.Infinite, Timeout.Infinite);
        }

        public bool IsWaiting
        {
            get { lock (gate) return pending != null; }
        }

        public bool TryArm(BridgeRequest request, int exitCode)
        {
            return exitCode == StartRetryPolicy.IdentityCheckFailedExitCode && TryArm(request);
        }

        public bool TryArm(BridgeRequest request)
        {
            if (request == null || !Wanted(request)) return false;
            lock (gate)
            {
                if (disposed) return false;
                pending = request;
                attempts = 0;
                steps = 0;
                timer.Change(DelayAfter(0), Timeout.Infinite);
            }
            RaiseChanged();
            return true;
        }

        public void Cancel()
        {
            BridgeRequest request;
            lock (gate) request = pending;
            if (request != null) Finish(request, StepResult.Cancelled);
        }

        public void Dispose()
        {
            lock (gate)
            {
                disposed = true;
                pending = null;
                timer.Dispose();
            }
        }

        internal static int DelayAfter(int attempt)
        {
            return attempt <= 5 ? 2000 : 5000;
        }

        internal StepResult Step()
        {
            BridgeRequest request;
            bool last;
            lock (gate)
            {
                request = pending;
                last = ++steps >= ModelChangeSteps && !settings.ManualBridgeWaitForever;
            }
            if (request == null) return StepResult.Idle;
            if (!Wanted(request) || sessionActive()) return Finish(request, StepResult.Cancelled);
            if (sessionOccupied()) return StepResult.Waiting;
            if (!controllerReady()) return last ? Fail(request) : StepResult.Waiting;
            if (!IsPending(request)) return StepResult.Cancelled;
            if (!Wanted(request) || sessionActive()) return Finish(request, StepResult.Cancelled);
            if (sessionOccupied()) return StepResult.Waiting;

            int exitCode;
            if (startSession(request, out exitCode)) return Finish(request, StepResult.Started);
            if (!IsPending(request)) return StepResult.Cancelled;
            if (!Wanted(request)) return Finish(request, StepResult.Cancelled);
            if (sessionActive() || sessionOccupied()) return StepResult.Waiting;
            if (exitCode == StartRetryPolicy.IdentityCheckFailedExitCode && !last) return StepResult.Waiting;
            return Fail(request);
        }

        private StepResult Fail(BridgeRequest request)
        {
            settings.ForcedProfile = "none";
            Finish(request, StepResult.Failed);
            if (failed != null) failed();
            return StepResult.Failed;
        }

        private bool Wanted(BridgeRequest request)
        {
            return (settings.ManualBridgeWaitForever || request.ModelChanged) &&
                   string.Equals(settings.ForcedProfile, "standard", StringComparison.OrdinalIgnoreCase);
        }

        private bool IsPending(BridgeRequest request)
        {
            lock (gate) return ReferenceEquals(pending, request);
        }

        private StepResult Finish(BridgeRequest request, StepResult result)
        {
            lock (gate)
            {
                if (!ReferenceEquals(pending, request)) return result;
                pending = null;
            }
            RaiseChanged();
            return result;
        }

        private void RaiseChanged()
        {
            if (changed != null) changed();
        }

        private void OnTimer(object state)
        {
            try
            {
                Step();
            }
            catch (Exception ex)
            {
                Common.AppLog.WriteLine("tray_crash.log", "[BridgeControllerWaiter] " + ex);
            }
            lock (gate)
            {
                if (!disposed && pending != null) timer.Change(DelayAfter(++attempts), Timeout.Infinite);
            }
        }
    }
}
