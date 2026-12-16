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

namespace ApexSenseBridgeTray.Common
{
    public static class CoverCacheService
    {
        // Store covers are 600x900 but the UI renders them at 38x52 to 132x176.
        // Decode at display size and retain only a bounded recent window.
        private const int DecodedCoverWidth = 360;
        private const int MaximumCachedCovers = 32;

        private static readonly string CacheDir = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "ApexSenseBridge", "cache", "covers");

        private sealed class CachedCover
        {
            public ImageSource Image;
            public LinkedListNode<string> Node;
        }

        private static readonly object MemoryCacheLock = new object();
        private static readonly Dictionary<string, CachedCover> MemoryCache =
            new Dictionary<string, CachedCover>(StringComparer.OrdinalIgnoreCase);
        private static readonly LinkedList<string> MemoryCacheOrder = new LinkedList<string>();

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

        public static ImageSource GetImage(string url, Action<ImageSource> onLoaded)
        {
            if (string.IsNullOrWhiteSpace(url))
            {
                return null;
            }

            // 1. Check in-memory cache
            ImageSource memImage;
            if (TryGetCachedCover(url, out memImage))
            {
                return memImage;
            }

            // 2. Check local disk cache
            string fileName = GetCacheFileName(url);
            string localPath = Path.Combine(CacheDir, fileName);

            if (File.Exists(localPath))
            {
                try
                {
                    var fileInfo = new FileInfo(localPath);
                    if (fileInfo.Length > 200)
                    {
                        var bmp = LoadBitmapFromFile(localPath);
                        if (bmp != null)
                        {
                            RememberCachedCover(url, bmp);
                            return bmp;
                        }
                    }
                }
                catch { }
            }

            // 3. Download in background if not found locally
            Task.Run(async () =>
            {
                try
                {
                    byte[] data = await HttpClient.GetByteArrayAsync(url);
                    if (data != null && data.Length > 200)
                    {
                        try
                        {
                            File.WriteAllBytes(localPath, data);
                        }
                        catch { }

                        Application.Current?.Dispatcher?.BeginInvoke(new Action(() =>
                        {
                            try
                            {
                                var bmp = LoadBitmapFromBytes(data);
                                if (bmp != null)
                                {
                                    RememberCachedCover(url, bmp);
                                    onLoaded?.Invoke(bmp);
                                }
                            }
                            catch { }
                        }));
                    }
                }
                catch
                {
                    // Fail silently, fallback placeholder stays active
                }
            });

            return null;
        }

        private static BitmapSource LoadBitmapFromFile(string path)
        {
            try
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                bmp.DecodePixelWidth = DecodedCoverWidth;
                bmp.UriSource = new Uri(path, UriKind.Absolute);
                bmp.EndInit();
                bmp.Freeze();
                return bmp;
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
                using (var ms = new MemoryStream(bytes))
                {
                    var bmp = new BitmapImage();
                    bmp.BeginInit();
                    bmp.CacheOption = BitmapCacheOption.OnLoad;
                    bmp.DecodePixelWidth = DecodedCoverWidth;
                    bmp.StreamSource = ms;
                    bmp.EndInit();
                    bmp.Freeze();
                    return bmp;
                }
            }
            catch
            {
                return null;
            }
        }

        private static bool TryGetCachedCover(string url, out ImageSource image)
        {
            lock (MemoryCacheLock)
            {
                CachedCover cached;
                if (!MemoryCache.TryGetValue(url, out cached))
                {
                    image = null;
                    return false;
                }
                MemoryCacheOrder.Remove(cached.Node);
                MemoryCacheOrder.AddFirst(cached.Node);
                image = cached.Image;
                return true;
            }
        }

        private static void RememberCachedCover(string url, ImageSource image)
        {
            lock (MemoryCacheLock)
            {
                CachedCover existing;
                if (MemoryCache.TryGetValue(url, out existing))
                {
                    existing.Image = image;
                    MemoryCacheOrder.Remove(existing.Node);
                    MemoryCacheOrder.AddFirst(existing.Node);
                    return;
                }
                if (MemoryCache.Count >= MaximumCachedCovers &&
                    MemoryCacheOrder.Last != null)
                {
                    string oldest = MemoryCacheOrder.Last.Value;
                    MemoryCacheOrder.RemoveLast();
                    MemoryCache.Remove(oldest);
                }
                MemoryCache[url] = new CachedCover
                {
                    Image = image,
                    Node = MemoryCacheOrder.AddFirst(url)
                };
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
