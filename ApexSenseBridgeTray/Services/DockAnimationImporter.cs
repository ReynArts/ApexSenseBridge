using System;
using System.Collections.Generic;
using System.IO;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ApexSenseBridgeTray.Services
{
    // Zero preserves the original sampling when re-positioning older presets.
    internal enum DockSampling : byte { Original, Matrix, Monochrome }

    internal struct DockImageFilter
    {
        public readonly DockSampling Mode;
        public readonly byte ShadowPercent;

        public DockImageFilter(DockSampling mode, int shadowPercent)
        {
            Mode = mode;
            ShadowPercent = (byte)Math.Max(0, Math.Min(50, shadowPercent));
        }

        public static readonly DockImageFilter Default = new DockImageFilter(DockSampling.Matrix, 20);
    }

    internal sealed class DockAnimationSourceFrame
    {
        public byte[] Bgra { get; set; }
        public int Width { get; set; }
        public int Height { get; set; }
    }

    // Decoded source frames (at most 48, each downscaled to <= 512 px on its
    // longest side) plus timing. Kept while the editor is open so the GIF can be
    // moved or zoomed without re-reading the file; the rendered LED frames are
    // what gets saved and uploaded.
    internal sealed class DockAnimationSource
    {
        public string Path { get; set; }
        public List<DockAnimationSourceFrame> Frames { get; set; }
        public int FrameDelayMs { get; set; }
        public int SourceFrameCount { get; set; }
        public int SourceWidth { get; set; }
        public int SourceHeight { get; set; }
        public bool Downsampled { get; set; }
    }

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
    // 162-LED charging-dock triangle. The image is fitted (cover, centred) into
    // the triangle's bounding square and sampled at each LED position;
    // transparent/near-black pixels leave the LED off. The source frames can be
    // shifted (offsetX/offsetY in [-1, 1] of the image size) and zoomed
    // (0.05..5.0 around the centre) so an off-centre GIF can be re-centred.
    internal static class DockAnimationImporter
    {
        internal static readonly int[] RowLengths = { 14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3 };
        private const int MaxSourceDimension = 512;

        internal static DockAnimationImportResult Import(string path)
        {
            var source = LoadSource(path);
            return new DockAnimationImportResult
            {
                Frames = Render(source, 0.0, 0.0, 1.0, DockImageFilter.Default),
                FrameDelayMs = source.FrameDelayMs,
                SourceFrameCount = source.SourceFrameCount,
                SourceWidth = source.SourceWidth,
                SourceHeight = source.SourceHeight,
                Downsampled = source.Downsampled
            };
        }

        internal static DockAnimationSource LoadSource(string path)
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
                    for (int index = 0; index < outCount; index++)
                    {
                        double position = outCount <= 1 ? 0.0 :
                            index * (sourceCount - 1.0) / (outCount - 1.0);
                        picks[index] = Math.Max(0, Math.Min(sourceCount - 1, (int)Math.Round(position)));
                    }
                }

                var frames = new List<DockAnimationSourceFrame>(outCount);
                var first = decoder.Frames[0];
                int sourceWidth = first.PixelWidth;
                int sourceHeight = first.PixelHeight;
                if (decoder is GifBitmapDecoder)
                {
                    var screen = decoder.Metadata;
                    sourceWidth = Math.Max(sourceWidth, ReadNumber(screen, "/logscrdesc/Width"));
                    sourceHeight = Math.Max(sourceHeight, ReadNumber(screen, "/logscrdesc/Height"));
                    CompositeGif(decoder, sourceWidth, sourceHeight, picks, frames);
                }
                else
                {
                    foreach (var pick in picks)
                    {
                        var frame = decoder.Frames[pick];
                        var scale = SourceScale(frame.PixelWidth, frame.PixelHeight);
                        frames.Add(DecodeFrame(frame, scale));
                    }
                }
                return new DockAnimationSource
                {
                    Path = path,
                    Frames = frames,
                    FrameDelayMs = periodMs,
                    SourceFrameCount = sourceCount,
                    SourceWidth = sourceWidth,
                    SourceHeight = sourceHeight,
                    Downsampled = outCount < sourceCount
                };
            }
        }

        private static double SourceScale(int width, int height)
        {
            if (width <= 0 || height <= 0)
                throw new InvalidDataException("The file contains an empty frame.");
            if ((long)width * height > 4096L * 4096L)
                throw new InvalidDataException("The image is too large (more than 4096 × 4096 pixels).");
            return Math.Min(1.0, (double)MaxSourceDimension / Math.Max(width, height));
        }

        private static DockAnimationSourceFrame DecodeFrame(BitmapSource source, double scale)
        {
            if (source.Format != PixelFormats.Bgra32)
                source = new FormatConvertedBitmap(source, PixelFormats.Bgra32, null, 0);
            if (scale < 1)
            {
                source = new TransformedBitmap(source, new ScaleTransform(scale, scale));
                if (source.Format != PixelFormats.Bgra32)
                    source = new FormatConvertedBitmap(source, PixelFormats.Bgra32, null, 0);
            }
            int width = source.PixelWidth, height = source.PixelHeight;
            var pixels = new byte[width * height * 4];
            source.CopyPixels(pixels, width * 4, 0);
            return new DockAnimationSourceFrame { Bgra = pixels, Width = width, Height = height };
        }

        private static int ReadNumber(BitmapMetadata metadata, string key)
        {
            return metadata != null && metadata.ContainsQuery(key) ? Convert.ToInt32(metadata.GetQuery(key)) : 0;
        }

        // GIF frames may contain only a changed rectangle. Compose on a common
        // canvas before sampling, including updates from frames skipped for the
        // 48-frame limit. Transparent background means an unlit dock LED.
        private static void CompositeGif(BitmapDecoder decoder, int width, int height,
                                         int[] picks, List<DockAnimationSourceFrame> output)
        {
            double scale = SourceScale(width, height);
            int w = Math.Max(1, (int)Math.Round(width * scale));
            int h = Math.Max(1, (int)Math.Round(height * scale));
            var canvas = new byte[w * h * 4];
            for (int i = 0; i < decoder.Frames.Count && output.Count < picks.Length; ++i)
            {
                var frame = decoder.Frames[i];
                var metadata = frame.Metadata as BitmapMetadata;
                int x = (int)Math.Round(ReadNumber(metadata, "/imgdesc/Left") * scale);
                int y = (int)Math.Round(ReadNumber(metadata, "/imgdesc/Top") * scale);
                int disposal = ReadNumber(metadata, "/grctlext/Disposal");
                bool emit = i == picks[output.Count];
                if (!emit && disposal == 3) continue;
                SourceScale(frame.PixelWidth, frame.PixelHeight);
                var tile = DecodeFrame(frame, scale);
                int columns = Math.Min(tile.Width, w - x);
                int rows = Math.Min(tile.Height, h - y);
                var destination = disposal == 3 ? (byte[])canvas.Clone() : canvas;
                for (int row = 0; row < rows && columns > 0; row++)
                {
                    int src = row * tile.Width * 4;
                    int dst = ((y + row) * w + x) * 4;
                    for (int col = 0; col < columns; col++, src += 4, dst += 4)
                    {
                        if (tile.Bgra[src + 3] == 0) continue;
                        destination[dst] = tile.Bgra[src];
                        destination[dst + 1] = tile.Bgra[src + 1];
                        destination[dst + 2] = tile.Bgra[src + 2];
                        destination[dst + 3] = tile.Bgra[src + 3];
                    }
                }
                if (emit)
                {
                    output.Add(new DockAnimationSourceFrame
                    {
                        Bgra = disposal == 3 ? destination : (byte[])canvas.Clone(),
                        Width = w, Height = h
                    });
                }
                if (disposal == 2 && columns > 0)
                    for (int row = 0; row < rows; row++)
                        Array.Clear(canvas, ((y + row) * w + x) * 4, columns * 4);
            }
        }

        internal static double ClampZoom(double value)
        {
            return Math.Max(0.05, Math.Min(5.0, value));
        }

        // Image extents in units of the 15 intervals between the outer LEDs.
        // Panning uses fractions of the original picture, independent of zoom.
        internal static void GetExtent(int width, int height, double zoom, out double x, out double y)
        {
            double scale = ClampZoom(zoom) / Math.Min(width, height);
            x = width * scale;
            y = height * scale;
        }

        internal static List<DockPresetFrame> Render(DockAnimationSource source,
                                                     double offsetX, double offsetY,
                                                     double zoom, DockImageFilter filter)
        {
            var rendered = new List<DockPresetFrame>();
            if (source == null || source.Frames == null) return rendered;
            offsetX = Math.Max(-1.0, Math.Min(1.0, offsetX));
            offsetY = Math.Max(-1.0, Math.Min(1.0, offsetY));
            zoom = ClampZoom(zoom);
            foreach (var frame in source.Frames)
                rendered.Add(RenderFrame(frame, offsetX, offsetY, zoom, filter));
            return rendered;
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

        internal static DockPresetFrame RenderFrame(DockAnimationSourceFrame frame, double offsetX,
                                                    double offsetY, double zoom, DockImageFilter filter)
        {
            int width = frame.Width, height = frame.Height;
            var rgb = new byte[DockPresetFrame.RgbLength];
            double extentX, extentY;
            GetExtent(width, height, zoom, out extentX, out extentY);
            // One LED pitch in source pixels. A one-pixel box at high zoom
            // gives bilinear interpolation, a larger box integrates fine detail.
            double dx = Math.Max(1, (width - 1) / (15 * extentX));
            double dy = Math.Max(1, (height - 1) / (15 * extentY));
            double cutoff = 255 * DockColorTools.SrgbToLinear(filter.ShadowPercent / 100.0);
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
                    double su = 0.5 + (u - 0.5) / extentX - offsetX;
                    double sv = 0.5 + (v - 0.5) / extentY - offsetY;
                    int index = led++ * 3;
                    if (su < 0 || su > 1 || sv < 0 || sv > 1) continue;
                    double px = su * (width - 1), py = sv * (height - 1);
                    if (filter.Mode == DockSampling.Original)
                    {
                        byte r, g, b;
                        SampleBgra(frame.Bgra, width, height, px, py, out r, out g, out b);
                        rgb[index] = DockColorTools.SrgbToLinearByte(r);
                        rgb[index + 1] = DockColorTools.SrgbToLinearByte(g);
                        rgb[index + 2] = DockColorTools.SrgbToLinearByte(b);
                    }
                    else
                    {
                        SampleArea(frame, px, py, dx, dy, filter.Mode, cutoff, rgb, index);
                    }
                }
            }
            return new DockPresetFrame(rgb);
        }

        private static readonly double[] Linear = BuildLinearTable();

        private static double[] BuildLinearTable()
        {
            var table = new double[256];
            for (int i = 0; i < table.Length; i++)
                table[i] = DockColorTools.SrgbToLinear(i / 255.0);
            return table;
        }

        private static void SampleArea(DockAnimationSourceFrame frame, double x, double y,
                                       double dx, double dy, DockSampling mode, double cutoff,
                                       byte[] rgb, int index)
        {
            double left = Math.Max(0, x + 0.5 - dx / 2);
            double right = Math.Min(frame.Width, x + 0.5 + dx / 2);
            double top = Math.Max(0, y + 0.5 - dy / 2);
            double bottom = Math.Min(frame.Height, y + 0.5 + dy / 2);
            double area = (right - left) * (bottom - top);
            double r = 0, g = 0, b = 0;
            var pixels = frame.Bgra;
            for (int sy = (int)top; sy < bottom; sy++)
            {
                double wy = Math.Min(bottom, sy + 1) - Math.Max(top, sy);
                int p = (sy * frame.Width + (int)left) * 4;
                for (int sx = (int)left; sx < right; sx++, p += 4)
                {
                    // Weight in linear light over black. Hidden colour in transparent
                    // GIF/PNG pixels must never tint neighbouring LEDs.
                    double weight = wy * (Math.Min(right, sx + 1) - Math.Max(left, sx)) * pixels[p + 3];
                    r += Linear[pixels[p + 2]] * weight;
                    g += Linear[pixels[p + 1]] * weight;
                    b += Linear[pixels[p]] * weight;
                }
            }
            r /= area;
            g /= area;
            b /= area;

            double peak = Math.Max(r, Math.Max(g, b));
            double low = Math.Min(r, Math.Min(g, b));
            double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            // Small differences in weak channels can become strong casts on
            // LEDs. Fade near-neutral shadows to grey, leaving saturated art alone.
            if (peak == 0) return;
            double neutral = Clamp01((48 - peak) / 24) * Clamp01((low / peak - 0.35) / 0.20);
            if (mode == DockSampling.Monochrome || neutral == 1)
            {
                if (luma >= cutoff)
                    rgb[index] = rgb[index + 1] = rgb[index + 2] = (byte)Math.Round(luma);
                return;
            }
            if (peak + (luma - peak) * neutral < cutoff) return;
            rgb[index] = (byte)Math.Round(r + (luma - r) * neutral);
            rgb[index + 1] = (byte)Math.Round(g + (luma - g) * neutral);
            rgb[index + 2] = (byte)Math.Round(b + (luma - b) * neutral);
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
