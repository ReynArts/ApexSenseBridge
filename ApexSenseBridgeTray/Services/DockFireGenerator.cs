using System;
using System.Collections.Generic;

namespace ApexSenseBridgeTray.Services
{
    // Procedural campfire animation for the 162-LED dock triangle.
    // The triangle is wide at the top and narrow at the bottom; the fire is
    // anchored at the bottom centre (hot yellow/white core), widens upward
    // into orange/red flame tongues and throws a few looping sparks.
    internal static class DockFireGenerator
    {
        internal const int DefaultFrameCount = 16;
        internal const int DefaultDelayMs = 90;
        internal const int MaxFrameCount = 48;
        internal const int LedCount = 162;
        internal const int RgbLength = LedCount * 3;

        private static readonly int[] RowLengths =
        {
            14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3
        };

        // Piecewise-linear heat -> visible sRGB palette. Stored bytes are linear
        // LED drive values, so each stop is converted with SrgbToLinearByte.
        private static readonly double[] StopHeat =
        {
            0.00, 0.15, 0.29, 0.43, 0.57, 0.71, 0.83, 0.92, 1.00
        };

        private static readonly byte[][] StopSrgb =
        {
            new byte[] { 0, 0, 0 },
            new byte[] { 58, 4, 0 },
            new byte[] { 145, 14, 0 },
            new byte[] { 226, 42, 0 },
            new byte[] { 255, 92, 4 },
            new byte[] { 255, 148, 24 },
            new byte[] { 255, 200, 60 },
            new byte[] { 255, 236, 140 },
            new byte[] { 255, 250, 220 }
        };

        // Raw row-major RGB triples in stored (linear LED drive) order, so the
        // generator stays testable without the dock-preset store.
        public static List<byte[]> Generate(int frameCount, int seed)
        {
            int count = Math.Max(1, Math.Min(MaxFrameCount, frameCount));
            var frames = new List<byte[]>(count);
            for (int frame = 0; frame < count; frame++)
            {
                var rgb = new byte[RgbLength];
                for (int led = 0; led < LedCount; led++)
                {
                    double heat = HeatAt(frame, count, seed, led);
                    ColorFromHeat(heat, out byte r, out byte g, out byte b);
                    rgb[led * 3] = r;
                    rgb[led * 3 + 1] = g;
                    rgb[led * 3 + 2] = b;
                }
                frames.Add(rgb);
            }
            return frames;
        }

        internal static double HeatAt(int frame, int frameCount, int seed, int led)
        {
            int row, col;
            LedLocation(led, out row, out col);
            int length = RowLengths[row];
            double x = length <= 1 ? 0.0 : (col - (length - 1) / 2.0) / ((length - 1) / 2.0);
            double h = (RowLengths.Length - 1 - row) / (double)(RowLengths.Length - 1); // 0 bottom .. 1 top
            double t = frame / (double)Math.Max(1, frameCount);
            double angle = 2.0 * Math.PI * t;

            // Flame body: narrow at the hot base, broadening into the wide top,
            // fading towards the top and the side edges.
            double width = 0.44 + 0.50 * Math.Pow(h, 0.80);
            double envelope = Math.Exp(-Math.Pow(x / width, 2.0) * 1.75);
            double vertical = 1.06 - 0.55 * h;

            // Loop-safe flicker: integer harmonics of the frame phase.
            double p1 = Phase(seed, 11);
            double p2 = Phase(seed, 23);
            double p3 = Phase(seed, 37);
            double wave = 0.50
                + 0.27 * Math.Sin(angle + h * 8.2 + x * 3.4 + p1)
                + 0.17 * Math.Sin(2.0 * angle - h * 13.0 + x * 7.0 + p2)
                + 0.10 * Math.Sin(3.0 * angle + h * 19.0 - x * 11.0 + p3);
            wave = Clamp01(wave);
            double heat = envelope * vertical * (0.40 + 0.74 * wave);

            // A licking tongue that wanders left/right and reaches higher on
            // some frames, so the silhouette is not a static cone.
            double p4 = Phase(seed, 53);
            double p5 = Phase(seed, 71);
            double tongueX = 0.45 * Math.Sin(angle + p4) + 0.22 * Math.Sin(2.0 * angle + p5);
            double tongueWidth = 0.34 + 0.10 * Math.Sin(2.0 * angle + p5);
            double tongue = Math.Exp(-Math.Pow((x - tongueX) / tongueWidth, 2.0))
                            * Math.Pow(h, 1.5)
                            * (0.10 + 0.10 * (0.5 + 0.5 * Math.Sin(2.0 * angle + p4)));
            heat = Math.Max(heat, tongue);

            // Glowing ember/log line at the very base.
            if (h < 0.15)
            {
                double ember = (0.20 + 0.055 * Math.Sin(2.0 * angle + x * 4.0 + p2))
                               * (0.55 + 0.45 * (1.0 - Math.Abs(x)));
                heat = Math.Max(heat, ember);
            }

            // Looping sparks: each spark starts at a seeded frame, rises a few
            // rows and fades; the pattern repeats after frameCount frames.
            int sparkCount = 7;
            double sparkStrength = 0.0;
            for (int s = 0; s < sparkCount; s++)
            {
                int start = (int)(Hash(seed, s, 5) % (uint)Math.Max(1, frameCount));
                int life = 5 + (int)(Hash(seed, s, 9) % 4u);
                int ageFrames = (frame - start + frameCount) % Math.Max(1, frameCount);
                if (ageFrames >= life) continue;
                double age = ageFrames / (double)life;
                double startRow = 13.5 - 4.0 * Hash(seed, s, 17); // rows 9.5 .. 13.5
                double sparkRow = startRow - age * (7.5 + 2.0 * Hash(seed, s, 29));
                if (sparkRow < -0.5) continue;
                double sparkX = -0.55 + 1.10 * Hash(seed, s, 31)
                                + 0.22 * Math.Sin(age * 5.0 + Phase(seed, 43 + s)) * age;
                double dx = (x - sparkX) / 0.34;
                double dy = (row - sparkRow) / 0.72;
                double d2 = dx * dx + dy * dy;
                if (d2 >= 1.0) continue;
                double strength = (1.0 - d2) * (1.0 - 0.45 * age);
                if (strength > sparkStrength) sparkStrength = strength;
            }
            if (sparkStrength > 0.12)
                heat = Math.Max(heat, 0.94 + 0.06 * sparkStrength);

            // Sparse dark gaps keep the upper flames from becoming a solid cone.
            if (h > 0.42 && envelope < 0.62 && (Hash(seed, led, frame) % 11u) == 0u)
                heat *= 0.55;

            return Clamp01(heat);
        }

        private static void ColorFromHeat(double heat, out byte r, out byte g, out byte b)
        {
            r = g = b = 0;
            if (heat <= StopHeat[0] || heat < 0.08) return;
            int upper = 1;
            while (upper < StopHeat.Length - 1 && heat > StopHeat[upper]) upper++;
            int lower = upper - 1;
            double span = StopHeat[upper] - StopHeat[lower];
            double f = span <= 0.0 ? 0.0 : Clamp01((heat - StopHeat[lower]) / span);
            byte[] a = StopSrgb[lower];
            byte[] c = StopSrgb[upper];
            byte sr = (byte)Math.Round(a[0] + (c[0] - a[0]) * f);
            byte sg = (byte)Math.Round(a[1] + (c[1] - a[1]) * f);
            byte sb = (byte)Math.Round(a[2] + (c[2] - a[2]) * f);
            r = DockColorTools.SrgbToLinearByte(sr);
            g = DockColorTools.SrgbToLinearByte(sg);
            b = DockColorTools.SrgbToLinearByte(sb);
        }

        private static void LedLocation(int led, out int row, out int col)
        {
            int left = led;
            for (row = 0; row < RowLengths.Length; row++)
            {
                if (left < RowLengths[row])
                {
                    col = left;
                    return;
                }
                left -= RowLengths[row];
            }
            row = RowLengths.Length - 1;
            col = RowLengths[row] - 1;
        }

        private static double Phase(int seed, int salt)
        {
            return (Hash(seed, salt, 101) % 6283u) / 1000.0;
        }

        private static uint Hash(int seed, int x, int y)
        {
            unchecked
            {
                uint h = (uint)seed * 2654435761u + (uint)x * 2246822519u + (uint)y * 3266489917u;
                h ^= h >> 16;
                h *= 0x7feb352du;
                h ^= h >> 15;
                h *= 0x846ca68bu;
                h ^= h >> 16;
                return h;
            }
        }

        private static double Clamp01(double value)
        {
            return value < 0.0 ? 0.0 : value > 1.0 ? 1.0 : value;
        }
    }
}
