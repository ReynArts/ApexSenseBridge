using System;

namespace ApexSenseBridgeTray.Services
{
    // Colour helpers shared by the dock preset editor and its tests.
    //
    // The dock treats the RGB bytes in its lighting blob as linear LED drive
    // levels: 255,31,31 (#FF1F1F in a normal sRGB picker) looks pink on the
    // dock because the small green/blue drive is much brighter in linear light.
    // The editor therefore converts the visible sRGB colour the user picks into
    // linear bytes when painting, and converts the stored linear bytes back to
    // sRGB for the preview, so the preview shows what the dock will show.
    internal static class DockColorTools
    {
        // The dock's brightness byte tops out at 60, which is the physical 100 %
        // (maximum) brightness. The older editor exposed the raw 1..100 byte as
        // "60 %", which made the preview dim a preset that was already at the
        // dock's maximum. The UI now works in physical percent 1..100.
        internal const int MaxBrightnessByte = 60;

        public static byte LinearToSrgbByte(byte linear)
        {
            return EncodeLinear(linear / 255.0);
        }

        public static byte SrgbToLinearByte(byte srgb)
        {
            return (byte)Math.Max(0, Math.Min(255,
                (int)Math.Round(SrgbToLinear(srgb / 255.0) * 255.0)));
        }

        // Preview a stored LED (linear bytes) at a physical brightness percent
        // (0..100), returning the sRGB colour to paint on screen.
        public static void PreviewColor(byte storedR, byte storedG, byte storedB,
                                        int physicalBrightnessPercent,
                                        out byte outR, out byte outG, out byte outB)
        {
            int percent = Math.Max(0, Math.Min(100, physicalBrightnessPercent));
            double scale = percent / 100.0;
            outR = EncodeLinear((storedR / 255.0) * scale);
            outG = EncodeLinear((storedG / 255.0) * scale);
            outB = EncodeLinear((storedB / 255.0) * scale);
        }

        public static int BrightnessByteToPercent(int byteValue)
        {
            int clamped = Math.Max(1, Math.Min(MaxBrightnessByte, byteValue));
            return Math.Max(1, Math.Min(100,
                (int)Math.Round(clamped * 100.0 / MaxBrightnessByte)));
        }

        public static int BrightnessPercentToByte(int percent)
        {
            int clamped = Math.Max(1, Math.Min(100, percent));
            return Math.Max(1, Math.Min(MaxBrightnessByte,
                (int)Math.Round(clamped * MaxBrightnessByte / 100.0)));
        }

        // Group colours by what they look like on screen (sRGB), not by the raw
        // linear drive bytes; the tolerance is in sRGB units.
        public static bool IsSameColorGroup(byte storedR1, byte storedG1, byte storedB1,
                                            byte storedR2, byte storedG2, byte storedB2,
                                            int tolerance)
        {
            int limit = Math.Max(0, tolerance);
            int r1 = LinearToSrgbByte(storedR1);
            int g1 = LinearToSrgbByte(storedG1);
            int b1 = LinearToSrgbByte(storedB1);
            int r2 = LinearToSrgbByte(storedR2);
            int g2 = LinearToSrgbByte(storedG2);
            int b2 = LinearToSrgbByte(storedB2);
            return Math.Abs(r1 - r2) <= limit &&
                   Math.Abs(g1 - g2) <= limit &&
                   Math.Abs(b1 - b2) <= limit;
        }

        public static bool IsLit(byte storedR, byte storedG, byte storedB)
        {
            return storedR != 0 || storedG != 0 || storedB != 0;
        }

        private static byte EncodeLinear(double linear)
        {
            if (linear <= 0.0) return 0;
            double srgb = LinearToSrgb(linear);
            return (byte)Math.Max(0, Math.Min(255, (int)Math.Round(srgb * 255.0)));
        }

        internal static double SrgbToLinear(double value)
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
