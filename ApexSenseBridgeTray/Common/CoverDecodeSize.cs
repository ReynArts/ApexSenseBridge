using System;

namespace ApexSenseBridgeTray.Common
{
    internal static class CoverDecodeSize
    {
        public const int BoxWidth = 360;
        public const int BoxHeight = 540;

        public static int DecodePixelWidth(int pixelWidth, int pixelHeight)
        {
            if (pixelWidth <= 0 || pixelHeight <= 0) return 0;
            double scale = Math.Max((double)BoxWidth / pixelWidth, (double)BoxHeight / pixelHeight);
            if (scale >= 1.0) return 0;
            return Math.Max(1, (int)Math.Round(pixelWidth * scale));
        }
    }
}
