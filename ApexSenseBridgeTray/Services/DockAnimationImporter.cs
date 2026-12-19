using System;
using System.Collections.Generic;
using System.IO;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ApexSenseBridgeTray.Services
{
    internal sealed class DockAnimationImportResult
    {
        public List<DockPresetFrame> Frames { get; set; }
        public int FrameDelayMs { get; set; }
        public int SourceFrameCount { get; set; }
        public int SourceWidth { get; set; }
        public int SourceHeight { get; set; }
        public bool Downsampled { get; set; }
    }

    // Turns an animated GIF, or a still PNG/JPEG/BMP, into frames for the
    // 162-LED charging-dock triangle. The image is fitted (cover, centered)
    // into the triangle's bounding square and sampled at each LED position;
    // transparent pixels are composited over black (LED off).
    internal static class DockAnimationImporter
    {
        private static readonly int[] RowLengths = { 14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3 };

        internal static DockAnimationImportResult Import(string path)
        {
            if (string.IsNullOrWhiteSpace(path)) throw new ArgumentException("No file selected.");
            if (!File.Exists(path)) throw new FileNotFoundException("The selected file was not found.", path);
            using (var stream = File.OpenRead(path))
            {
                BitmapDecoder decoder;
                try
                {
                    decoder = BitmapDecoder.Create(stream,
                        BitmapCreateOptions.PreservePixelFormat,
                        BitmapCacheOption.OnLoad);
                }
                catch (Exception ex)
                {
                    throw new InvalidDataException("Unsupported or damaged image/animation file: " + ex.Message, ex);
                }
                if (decoder.Frames == null || decoder.Frames.Count == 0)
                    throw new InvalidDataException("The file contains no image frames.");
                int sourceCount = decoder.Frames.Count;
                var delays = new int[sourceCount];
                for (int index = 0; index < sourceCount; index++)
                    delays[index] = ReadDelayMs(decoder.Frames[index]);

                int outCount = Math.Min(sourceCount, DockPresetSet.MaxFrames);
                double totalDurationMs = 0.0;
                foreach (var delay in delays) totalDurationMs += delay;
                int periodMs = 100;
                if (sourceCount > 1 && sourceCount > DockPresetSet.MaxFrames)
                {
                    // Choose a period on the dock's 20 ms grid that fits the
                    // whole loop into 48 frames, then use as many frames as
                    // needed to keep the original total duration.
                    int period = RoundDelayUpMs(totalDurationMs / DockPresetSet.MaxFrames);
                    int wanted = (int)Math.Round(totalDurationMs / period,
                                                 MidpointRounding.AwayFromZero);
                    outCount = Math.Max(1, Math.Min(DockPresetSet.MaxFrames, wanted));
                    periodMs = RoundDelayMs(totalDurationMs / outCount);
                }
                else if (sourceCount > 1)
                {
                    periodMs = RoundDelayMs(totalDurationMs / sourceCount);
                }
                var picks = new int[outCount];
                if (outCount == sourceCount)
                {
                    for (int index = 0; index < outCount; index++) picks[index] = index;
                }
                else
                {
                    // Spread the shortened animation over the whole source so
                    // long GIFs keep their overall loop duration.
                    for (int index = 0; index < outCount; index++)
                    {
                        double position = outCount <= 1 ? 0.0 :
                            index * (sourceCount - 1.0) / (outCount - 1.0);
                        picks[index] = Math.Max(0, Math.Min(sourceCount - 1, (int)Math.Round(position)));
                    }
                }

                var frames = new List<DockPresetFrame>(outCount);
                int sourceWidth = 0;
                int sourceHeight = 0;
                foreach (var pick in picks)
                {
                    var frame = decoder.Frames[pick];
                    BitmapSource source = frame;
                    if (source.Format != PixelFormats.Bgra32)
                    {
                        source = new FormatConvertedBitmap(frame, PixelFormats.Bgra32, null, 0);
                    }
                    int width = source.PixelWidth;
                    int height = source.PixelHeight;
                    if (width <= 0 || height <= 0)
                        throw new InvalidDataException("The file contains an empty frame.");
                    if ((long)width * height > 4096L * 4096L)
                        throw new InvalidDataException("The image is too large (more than 4096 × 4096 pixels).");
                    if (sourceWidth == 0)
                    {
                        sourceWidth = width;
                        sourceHeight = height;
                    }
                    var stride = width * 4;
                    var pixels = new byte[stride * height];
                    source.CopyPixels(pixels, stride, 0);
                    frames.Add(RenderFrame(pixels, width, height));
                }
                return new DockAnimationImportResult
                {
                    Frames = frames,
                    FrameDelayMs = periodMs,
                    SourceFrameCount = sourceCount,
                    SourceWidth = sourceWidth,
                    SourceHeight = sourceHeight,
                    Downsampled = outCount < sourceCount
                };
            }
        }

        private static int ReadDelayMs(BitmapFrame frame)
        {
            try
            {
                var metadata = frame.Metadata as BitmapMetadata;
                if (metadata != null && metadata.ContainsQuery("/grctlext/Delay"))
                {
                    object value = metadata.GetQuery("/grctlext/Delay");
                    if (value != null)
                    {
                        int centiseconds = Convert.ToInt32(value);
                        if (centiseconds > 0)
                        {
                            // GIF stores the delay in 1/100 s; the dock uses
                            // 20 ms steps, so round to its grid.
                            return RoundDelayMs(centiseconds * 10.0);
                        }
                    }
                }
            }
            catch { }
            return 100;
        }

        internal static int RoundDelayMs(double milliseconds)
        {
            if (double.IsNaN(milliseconds) || milliseconds <= 0.0) return 100;
            double units = Math.Round(milliseconds / 20.0, MidpointRounding.AwayFromZero);
            int rounded = (int)units * 20;
            return Math.Max(DockPresetSet.MinFrameDelayMs,
                            Math.Min(DockPresetSet.MaxFrameDelayMs, rounded));
        }

        internal static int RoundDelayUpMs(double milliseconds)
        {
            if (double.IsNaN(milliseconds) || milliseconds <= 0.0)
                return DockPresetSet.MinFrameDelayMs;
            int units = (int)Math.Ceiling(milliseconds / 20.0);
            int rounded = units * 20;
            return Math.Max(DockPresetSet.MinFrameDelayMs,
                            Math.Min(DockPresetSet.MaxFrameDelayMs, rounded));
        }

        internal static DockPresetFrame RenderFrame(byte[] bgra, int width, int height)
        {
            var rgb = new byte[DockPresetFrame.RgbLength];
            double aspect = (double)width / height;
            int led = 0;
            for (int row = 0; row < RowLengths.Length; row++)
            {
                int length = RowLengths[row];
                for (int col = 0; col < length; col++)
                {
                    double x = col - (length - 1) / 2.0;
                    double y = row;
                    // Bounding square of the triangle: 16 columns wide, 16 rows high.
                    double u = Clamp01((x + 7.5) / 15.0);
                    double v = Clamp01(y / 15.0);
                    double su;
                    double sv;
                    if (aspect > 1.0)
                    {
                        double scale = 1.0 / aspect;
                        su = 0.5 + (u - 0.5) * scale;
                        sv = v;
                    }
                    else
                    {
                        double scale = aspect;
                        su = u;
                        sv = 0.5 + (v - 0.5) * scale;
                    }
                    byte r, g, b;
                    SampleBgra(bgra, width, height, su * (width - 1), sv * (height - 1), out r, out g, out b);
                    rgb[led * 3] = r;
                    rgb[led * 3 + 1] = g;
                    rgb[led * 3 + 2] = b;
                    led++;
                }
            }
            return new DockPresetFrame(rgb);
        }

        private static double Clamp01(double value)
        {
            return value < 0.0 ? 0.0 : value > 1.0 ? 1.0 : value;
        }

        private static void SampleBgra(byte[] pixels, int width, int height,
                                       double x, double y,
                                       out byte red, out byte green, out byte blue)
        {
            if (x < 0.0) x = 0.0;
            if (y < 0.0) y = 0.0;
            if (x > width - 1) x = width - 1;
            if (y > height - 1) y = height - 1;
            int x0 = (int)Math.Floor(x);
            int y0 = (int)Math.Floor(y);
            int x1 = Math.Min(x0 + 1, width - 1);
            int y1 = Math.Min(y0 + 1, height - 1);
            double fx = x - x0;
            double fy = y - y0;

            double b = SampleChannel(pixels, width, x0, y0, x1, y1, fx, fy, 0);
            double g = SampleChannel(pixels, width, x0, y0, x1, y1, fx, fy, 1);
            double r = SampleChannel(pixels, width, x0, y0, x1, y1, fx, fy, 2);
            double a = SampleChannel(pixels, width, x0, y0, x1, y1, fx, fy, 3) / 255.0;
            if (a <= 0.0)
            {
                red = green = blue = 0;
                return;
            }
            // Composite straight-alpha pixels over a black (unlit LED) background.
            red = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(r * a)));
            green = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(g * a)));
            blue = (byte)Math.Max(0, Math.Min(255, (int)Math.Round(b * a)));
            // Treat near-black GIF/image backgrounds as unlit LEDs.
            if (red <= 16 && green <= 16 && blue <= 16)
            {
                red = green = blue = 0;
            }
        }

        private static double SampleChannel(byte[] pixels, int width,
                                            int x0, int y0, int x1, int y1,
                                            double fx, double fy, int channel)
        {
            double p00 = pixels[(y0 * width + x0) * 4 + channel];
            double p10 = pixels[(y0 * width + x1) * 4 + channel];
            double p01 = pixels[(y1 * width + x0) * 4 + channel];
            double p11 = pixels[(y1 * width + x1) * 4 + channel];
            double top = p00 + (p10 - p00) * fx;
            double bottom = p01 + (p11 - p01) * fx;
            return top + (bottom - top) * fy;
        }
    }
}
