using System;
using System.Collections.Generic;
using System.Diagnostics;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class GameAudioProcess
    {
        private const long ReplacementFactor = 2;

        private readonly Dictionary<uint, string> forcedBridgeGames = new Dictionary<uint, string>();
        private uint current;

        public void ObserveForcedBridgeGame(uint processId, string game)
        {
            if (processId == 0 || string.IsNullOrWhiteSpace(game)) return;
            lock (forcedBridgeGames) forcedBridgeGames[processId] = game;
        }

        public void ClearForcedBridgeGames()
        {
            lock (forcedBridgeGames) forcedBridgeGames.Clear();
        }

        public uint SelectForcedBridgeGame(Func<uint, long> memory, out string game)
        {
            lock (forcedBridgeGames)
            {
                foreach (var processId in new List<uint>(forcedBridgeGames.Keys))
                    if (memory(processId) <= 0) forcedBridgeGames.Remove(processId);
                var selected = Select(forcedBridgeGames.Keys, memory);
                if (!forcedBridgeGames.TryGetValue(selected, out game)) game = null;
                return selected;
            }
        }

        public uint Select(IEnumerable<uint> processIds, Func<uint, long> memory)
        {
            uint largest = 0;
            long largestMemory = 0;
            long currentMemory = 0;
            foreach (var processId in processIds)
            {
                if (processId == 0) continue;
                var used = memory(processId);
                if (used <= 0) continue;
                if (processId == current) currentMemory = used;
                if (used <= largestMemory) continue;
                largest = processId;
                largestMemory = used;
            }
            if (currentMemory == 0 || largestMemory / ReplacementFactor > currentMemory) current = largest;
            return current;
        }

        internal static long WorkingSet(uint processId)
        {
            try
            {
                using (var process = Process.GetProcessById((int)processId)) return process.WorkingSet64;
            }
            catch
            {
                return 0;
            }
        }
    }
}
