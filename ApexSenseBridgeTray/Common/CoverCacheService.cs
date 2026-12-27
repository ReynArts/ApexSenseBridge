using System;
using System.Collections.Generic;
using System.IO;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace ApexSenseBridgeTray.Common
{
    public static class CoverCacheService
    {
        private const int MaximumCachedCovers = 32;
        private const int MinimumCoverBytes = 200;
        private static readonly TimeSpan FailedDownloadRetryDelay = TimeSpan.FromMinutes(2);

        private static readonly string CacheDir = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "ApexSenseBridge", "cache", "covers");

        private static readonly object MemoryCacheLock = new object();
        private static readonly BoundedLruCache<string, ImageSource> MemoryCache =
            new BoundedLruCache<string, ImageSource>(MaximumCachedCovers, StringComparer.OrdinalIgnoreCase);
        private sealed class CoverRequest
        {
            public Action<ImageSource> OnLoaded;
            public Func<bool> IsWanted;
        }

        private static readonly Dictionary<string, List<CoverRequest>> PendingDownloads =
            new Dictionary<string, List<CoverRequest>>(StringComparer.OrdinalIgnoreCase);
        private static readonly Dictionary<string, DateTime> FailedDownloads =
            new Dictionary<string, DateTime>(StringComparer.OrdinalIgnoreCase);

        private static readonly HttpClient HttpClient = new HttpClient { Timeout = TimeSpan.FromSeconds(8) };

        static CoverCacheService()
        {
            try
            {
                if (!Directory.Exists(CacheDir))
                {
                    Directory.CreateDirectory(CacheDir);
                }
            }
            catch { }
        }

        public static ImageSource GetImage(string url, Action<ImageSource> onLoaded, Func<bool> isWanted = null)
        {
            if (string.IsNullOrWhiteSpace(url))
            {
                return null;
            }

            ImageSource cached;
            lock (MemoryCacheLock)
            {
                if (MemoryCache.TryGet(url, out cached))
                {
                    return cached;
                }
            }

            string localPath = Path.Combine(CacheDir, GetCacheFileName(url));
            var fromDisk = LoadBitmapFromFile(localPath);
            if (fromDisk != null)
            {
                lock (MemoryCacheLock)
                {
                    MemoryCache.Set(url, fromDisk);
                }
                return fromDisk;
            }

            StartDownload(url, localPath, new CoverRequest { OnLoaded = onLoaded, IsWanted = isWanted });
            return null;
        }

        public static void ClearMemoryCache()
        {
            lock (MemoryCacheLock)
            {
                MemoryCache.Clear();
            }
        }

        private static void StartDownload(string url, string localPath, CoverRequest request)
        {
            lock (MemoryCacheLock)
            {
                List<CoverRequest> waiting;
                if (PendingDownloads.TryGetValue(url, out waiting))
                {
                    waiting.Add(request);
                    return;
                }
                DateTime failedAt;
                if (FailedDownloads.TryGetValue(url, out failedAt) &&
                    DateTime.UtcNow - failedAt < FailedDownloadRetryDelay)
                {
                    return;
                }
                FailedDownloads.Remove(url);
                waiting = new List<CoverRequest> { request };
                PendingDownloads[url] = waiting;
            }

            Task.Run(async () =>
            {
                byte[] data = null;
                try
                {
                    data = await HttpClient.GetByteArrayAsync(url).ConfigureAwait(false);
                    if (data != null && data.Length > MinimumCoverBytes)
                    {
                        SaveCoverFile(localPath, data);
                    }
                    else
                    {
                        data = null;
                    }
                }
                catch
                {
                    data = null;
                }
                FinishDownloadOnUiThread(url, data);
            });
        }

        private static void FinishDownloadOnUiThread(string url, byte[] data)
        {
            Dispatcher dispatcher = Application.Current != null ? Application.Current.Dispatcher : null;
            if (dispatcher == null)
            {
                lock (MemoryCacheLock) PendingDownloads.Remove(url);
                return;
            }
            dispatcher.BeginInvoke(new Action(() => CompleteDownload(url, data)));
        }

        private static void CompleteDownload(string url, byte[] data)
        {
            List<CoverRequest> waiting;
            lock (MemoryCacheLock)
            {
                if (!PendingDownloads.TryGetValue(url, out waiting)) return;
                PendingDownloads.Remove(url);
            }

            // A shelf can be hidden or a row scrolled away during the download.
            // Check demand on the UI thread before allocating a decoded bitmap.
            waiting.RemoveAll(request => request.IsWanted != null && !request.IsWanted());
            if (waiting.Count == 0) return;
            var image = data != null ? LoadBitmapFromBytes(data) : null;
            lock (MemoryCacheLock)
            {
                if (image == null)
                {
                    FailedDownloads[url] = DateTime.UtcNow;
                    return;
                }
                MemoryCache.Set(url, image);
            }
            foreach (var request in waiting)
            {
                try { request.OnLoaded?.Invoke(image); }
                catch { }
            }
        }

        private static void SaveCoverFile(string localPath, byte[] data)
        {
            string partialPath = localPath + ".part";
            try
            {
                File.WriteAllBytes(partialPath, data);
                if (File.Exists(localPath)) File.Delete(localPath);
                File.Move(partialPath, localPath);
            }
            catch
            {
                try { File.Delete(partialPath); }
                catch { }
            }
        }

        private static BitmapSource LoadBitmapFromFile(string path)
        {
            try
            {
                var info = new FileInfo(path);
                if (!info.Exists || info.Length <= MinimumCoverBytes) return null;
                return DecodeCover(() => new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read));
            }
            catch
            {
                return null;
            }
        }

        private static BitmapSource LoadBitmapFromBytes(byte[] bytes)
        {
            try
            {
                return DecodeCover(() => new MemoryStream(bytes, false));
            }
            catch
            {
                return null;
            }
        }

        private static BitmapSource DecodeCover(Func<Stream> openStream)
        {
            int decodePixelWidth;
            using (var probeStream = openStream())
            {
                var frame = BitmapDecoder.Create(probeStream, BitmapCreateOptions.DelayCreation, BitmapCacheOption.None).Frames[0];
                decodePixelWidth = CoverDecodeSize.DecodePixelWidth(frame.PixelWidth, frame.PixelHeight);
            }
            using (var stream = openStream())
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                if (decodePixelWidth > 0) bmp.DecodePixelWidth = decodePixelWidth;
                bmp.StreamSource = stream;
                bmp.EndInit();
                bmp.Freeze();
                return bmp;
            }
        }

        private static string GetCacheFileName(string url)
        {
            using (var md5 = MD5.Create())
            {
                byte[] hash = md5.ComputeHash(Encoding.UTF8.GetBytes(url));
                var sb = new StringBuilder();
                for (int i = 0; i < hash.Length; i++)
                {
                    sb.Append(hash[i].ToString("x2"));
                }
                sb.Append(".jpg");
                return sb.ToString();
            }
        }
    }
}
