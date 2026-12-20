using System;

namespace ApexSenseBridgeTray.Services
{
    // Colour helpers shared by the dock preset editor and its tests.
    internal static class DockColorTools
    {
        // The dock receives the RGB bytes plus a 1..100 brightness byte and dims
        // the LEDs in linear light (PWM). To make the on-screen preview match the
        // dock, scale in linear light and encode back to sRGB instead of simply
        // multiplying the sRGB bytes.
        public static void ApplyBrightness(byte r, byte g, byte b, int brightnessPercent,
                                           out byte outR, out byte outG, out byte outB)
        {
            int percent = Math.Max(0, Math.Min(100, brightnessPercent));
            if (percent >= 100)
            {
                outR = r;
                outG = g;
                outB = b;
                return;
            }
            double scale = percent / 100.0;
            outR = ScaleChannel(r, scale);
            outG = ScaleChannel(g, scale);
            outB = ScaleChannel(b, scale);
        }

        // Chebyshev distance per channel: 0 selects only exact colours, a larger
        // tolerance groups neighbouring shades (gradients, anti-aliased edges).
        public static bool IsSameColorGroup(byte r1, byte g1, byte b1,
                                            byte r2, byte g2, byte b2,
                                            int tolerance)
        {
            int limit = Math.Max(0, tolerance);
            return Math.Abs(r1 - r2) <= limit &&
                   Math.Abs(g1 - g2) <= limit &&
                   Math.Abs(b1 - b2) <= limit;
        }

        public static bool IsLit(byte r, byte g, byte b)
        {
            return r != 0 || g != 0 || b != 0;
        }

        private static byte ScaleChannel(byte value, double scale)
        {
            if (value == 0 || scale <= 0.0) return 0;
            double linear = SrgbToLinear(value / 255.0) * scale;
            double srgb = LinearToSrgb(linear);
            return (byte)Math.Max(0, Math.Min(255, (int)Math.Round(srgb * 255.0)));
        }

        private static double SrgbToLinear(double value)
        {
            if (value <= 0.04045) return value / 12.92;
            return Math.Pow((value + 0.055) / 1.055, 2.4);
        }

        private static double LinearToSrgb(double value)
        {
            if (value <= 0.0031308) return value * 12.92;
            return 1.055 * Math.Pow(value, 1.0 / 2.4) - 0.055;
        }
    }
}
