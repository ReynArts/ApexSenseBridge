using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace ApexSenseBridge.Security
{
    public static class ReleaseSecurity
    {
        private const string ExpectedAssetName = "ApexSenseBridge-Setup.exe";
        private const string ExpectedProductName = "ApexSenseBridge";        private const string ExpectedDownloadPrefix =
            "/ReynArts/ApexSenseBridge/releases/download/";
        private const string ProjectTestCertificateSha256 =
            "1A08B215F38AB47D6363F2F17B44FC671B1E63DC06D15A5D5770E6C30F64A594";
        private const uint TrustOk = 0;
        private const uint CertUntrustedRoot = 0x800B0109;
        private const uint StateActionVerify = 1;
        private const uint StateActionClose = 2;

        private static readonly Guid WinTrustActionGenericVerifyV2 =
            new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct WinTrustFileInfo
        {
            public uint StructSize;
            [MarshalAs(UnmanagedType.LPWStr)]
            public string FilePath;
            public IntPtr FileHandle;
            public IntPtr KnownSubject;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct WinTrustData
        {
            public uint StructSize;
            public IntPtr PolicyCallbackData;
            public IntPtr SipClientData;
            public uint UiChoice;
            public uint RevocationChecks;
            public uint UnionChoice;
            public IntPtr FileInfo;
            public uint StateAction;
            public IntPtr StateData;
            public IntPtr UrlReference;
            public uint ProviderFlags;
            public uint UiContext;
        }

        [DllImport("wintrust.dll", ExactSpelling = true, SetLastError = true,
            CharSet = CharSet.Unicode)]
        private static extern uint WinVerifyTrust(
            IntPtr windowHandle,
            [In] ref Guid actionId,
            [In] ref WinTrustData trustData);

        [StructLayout(LayoutKind.Sequential)]
        private struct CryptProviderCert
        {
            public uint StructSize;
            public IntPtr CertContext;
        }

        [DllImport("wintrust.dll", ExactSpelling = true)]
        private static extern IntPtr WTHelperProvDataFromStateData(IntPtr stateData);

        [DllImport("wintrust.dll", ExactSpelling = true)]
        private static extern IntPtr WTHelperGetProvSignerFromChain(
            IntPtr providerData, uint signerIndex,
            [MarshalAs(UnmanagedType.Bool)] bool counterSigner, uint counterSignerIndex);

        [DllImport("wintrust.dll", ExactSpelling = true)]
        private static extern IntPtr WTHelperGetProvCertFromChain(
            IntPtr signer, uint certificateIndex);

        public static bool IsExpectedSetupAsset(string name, string downloadUrl)
        {
            if (!string.Equals(name, ExpectedAssetName,
                StringComparison.OrdinalIgnoreCase))
            {
                return false;
            }

            Uri uri;
            return Uri.TryCreate(downloadUrl, UriKind.Absolute, out uri) &&
                   string.Equals(uri.Scheme, Uri.UriSchemeHttps,
                       StringComparison.OrdinalIgnoreCase) &&
                   string.Equals(uri.Host, "github.com",
                       StringComparison.OrdinalIgnoreCase) &&
                   uri.AbsolutePath.StartsWith(ExpectedDownloadPrefix,
                       StringComparison.OrdinalIgnoreCase);
        }

        public static bool VerifyInstaller(
            string installerPath,
            string expectedVersion,
            string currentBinaryPath,
            out string error)
        {
            error = null;
            if (string.IsNullOrWhiteSpace(installerPath) ||
                !File.Exists(installerPath))
            {
                error = "The downloaded setup file is missing.";
                return false;
            }

            var versionInfo = FileVersionInfo.GetVersionInfo(installerPath);
            if (!IsExpectedProductName(versionInfo.ProductName))
            {
                error = "The downloaded executable is not an ApexSenseBridge setup.";
                return false;
            }

            if (!string.IsNullOrWhiteSpace(expectedVersion) &&
                !MatchesReleaseVersion(versionInfo.ProductVersion, expectedVersion))
            {
                error = "The setup version does not match the selected GitHub release.";
                return false;
            }

            if (!HasAcceptedSignature(installerPath))
            {
                error = "The setup Authenticode signature is missing or untrusted.";
                return false;
            }

            try
            {
                if (string.IsNullOrWhiteSpace(currentBinaryPath) ||
                    !File.Exists(currentBinaryPath))
                {
                    error = "The installed updater binary could not be identified.";
                    return false;
                }

                using (var installerCertificate = new X509Certificate2(
                    X509Certificate.CreateFromSignedFile(installerPath)))
                {
                    string currentSubject = HasPublisherSignature(currentBinaryPath)
                        ? ReadSignerSubject(currentBinaryPath)
                        : string.Empty;
                    bool accepted = string.IsNullOrEmpty(currentSubject)
                        ? !string.IsNullOrEmpty(installerCertificate.Subject)
                        : IsSamePublisher(installerCertificate.Subject, currentSubject);
                    if (!accepted)
                    {
                        error = "The setup signer differs from the installed ApexSenseBridge publisher.";
                        return false;
                    }
                }
            }
            catch (Exception ex)
            {
                error = "The setup publisher could not be verified: " + ex.Message;
                return false;
            }

            return true;
        }

        internal static string NormalizeVersionField(string value)
        {
            if (value == null)
            {
                return string.Empty;
            }

            int start = 0;
            int end = value.Length;
            while (start < end && IsFieldPadding(value[start]))
            {
                start++;
            }

            while (end > start && IsFieldPadding(value[end - 1]))
            {
                end--;
            }

            return value.Substring(start, end - start);
        }

        internal static bool IsExpectedProductName(string productName)
        {
            return string.Equals(NormalizeVersionField(productName),
                ExpectedProductName, StringComparison.OrdinalIgnoreCase);
        }

        internal static bool MatchesReleaseVersion(
            string productVersion, string expectedVersion)
        {
            string expectedLabel;
            string actualLabel;
            Version expected;
            Version actual;
            return TrySplitVersion(
                       NormalizeVersionField(expectedVersion).TrimStart('v', 'V'),
                       out expected, out expectedLabel) &&
                   TrySplitVersion(NormalizeVersionField(productVersion),
                       out actual, out actualLabel) &&
                   expected.Major == actual.Major &&
                   expected.Minor == actual.Minor &&
                   expected.Build == actual.Build &&
                   (actualLabel.Length == 0 ||
                    string.Equals(actualLabel, expectedLabel,
                        StringComparison.OrdinalIgnoreCase));
        }

        private static bool TrySplitVersion(
            string value, out Version version, out string label)
        {
            int dash = value.IndexOf('-');
            label = dash < 0 ? string.Empty : value.Substring(dash);
            return Version.TryParse(dash < 0 ? value : value.Substring(0, dash), out version) &&
                   label.Length != 1;
        }

        internal static bool IsSamePublisher(
            string installerSubject, string installedSubject)
        {
            return !string.IsNullOrEmpty(installerSubject) &&
                   string.Equals(installerSubject, installedSubject,
                       StringComparison.OrdinalIgnoreCase);
        }

        internal static bool IsGithubReleaseDownloadUrl(string downloadUrl)
        {
            Uri uri;
            return Uri.TryCreate(downloadUrl, UriKind.Absolute, out uri) &&
                   string.Equals(uri.Scheme, Uri.UriSchemeHttps,
                       StringComparison.OrdinalIgnoreCase) &&
                   string.Equals(uri.Host, "github.com",
                       StringComparison.OrdinalIgnoreCase) &&
                   uri.AbsolutePath.StartsWith(ExpectedDownloadPrefix,
                       StringComparison.OrdinalIgnoreCase);
        }

        internal static string ReadSignerSubject(string path)
        {
            try
            {
                using (var certificate = new X509Certificate2(
                    X509Certificate.CreateFromSignedFile(path)))
                {
                    return certificate.Subject;
                }
            }
            catch (CryptographicException)
            {
                return string.Empty;
            }
        }

        internal static bool IsAcceptedPublisher(
            string signerSubject, string installedSubject)
        {
            return string.IsNullOrEmpty(installedSubject)
                ? !string.IsNullOrEmpty(signerSubject)
                : IsSamePublisher(signerSubject, installedSubject);
        }

        private static bool IsFieldPadding(char value)
        {
            return value == '\0' || char.IsWhiteSpace(value);
        }

        internal static bool HasTrustedAuthenticodeSignature(string path)
        {
            byte[] signer;
            return VerifySignature(path, out signer) == TrustOk;
        }

        internal static bool HasAcceptedSignature(string path)
        {
            byte[] signer;
            uint status = VerifySignature(path, out signer);
            return status == TrustOk || IsProjectTestSignature(status, signer);
        }

        internal static bool HasPublisherSignature(string path)
        {
            byte[] signer;
            uint status = VerifySignature(path, out signer);
            return status == TrustOk && !IsProjectTestSignature(status, signer);
        }

        internal static bool IsProjectTestSignature(uint status, byte[] signer)
        {
            if ((status != TrustOk && status != CertUntrustedRoot) ||
                signer == null || signer.Length == 0)
            {
                return false;
            }

            using (var sha = SHA256.Create())
            {
                return string.Equals(
                    BitConverter.ToString(sha.ComputeHash(signer)).Replace("-", string.Empty),
                    ProjectTestCertificateSha256, StringComparison.Ordinal);
            }
        }

        private static byte[] ReadVerifiedSigner(IntPtr stateData)
        {
            if (stateData == IntPtr.Zero) return null;
            IntPtr provider = WTHelperProvDataFromStateData(stateData);
            if (provider == IntPtr.Zero) return null;
            IntPtr signer = WTHelperGetProvSignerFromChain(provider, 0, false, 0);
            if (signer == IntPtr.Zero) return null;
            IntPtr certificatePointer = WTHelperGetProvCertFromChain(signer, 0);
            if (certificatePointer == IntPtr.Zero) return null;
            var certificate = (CryptProviderCert)Marshal.PtrToStructure(
                certificatePointer, typeof(CryptProviderCert));
            if (certificate.CertContext == IntPtr.Zero) return null;
            using (var parsed = new X509Certificate2(certificate.CertContext))
            {
                return parsed.RawData;
            }
        }

        internal static uint VerifySignature(string path, out byte[] signer)
        {
            signer = null;
            var fileInfo = new WinTrustFileInfo
            {
                StructSize = (uint)Marshal.SizeOf(typeof(WinTrustFileInfo)),
                FilePath = path,
                FileHandle = IntPtr.Zero,
                KnownSubject = IntPtr.Zero
            };

            IntPtr fileInfoPointer = IntPtr.Zero;
            try
            {
                fileInfoPointer = Marshal.AllocCoTaskMem(
                    Marshal.SizeOf(typeof(WinTrustFileInfo)));
                Marshal.StructureToPtr(fileInfo, fileInfoPointer, false);

                var trustData = new WinTrustData
                {
                    StructSize = (uint)Marshal.SizeOf(typeof(WinTrustData)),
                    UiChoice = 2, // WTD_UI_NONE
                    RevocationChecks = 0, // WTD_REVOKE_NONE
                    UnionChoice = 1, // WTD_CHOICE_FILE
                    FileInfo = fileInfoPointer,
                    StateAction = StateActionVerify,
                    ProviderFlags = 0x00001000 // WTD_CACHE_ONLY_URL_RETRIEVAL
                };
                var action = WinTrustActionGenericVerifyV2;
                uint status = WinVerifyTrust(new IntPtr(-1), ref action, ref trustData);
                try
                {
                    signer = ReadVerifiedSigner(trustData.StateData);
                }
                catch (CryptographicException)
                {
                    signer = null;
                }
                finally
                {
                    trustData.StateAction = StateActionClose;
                    WinVerifyTrust(new IntPtr(-1), ref action, ref trustData);
                }

                return status;
            }
            finally
            {
                if (fileInfoPointer != IntPtr.Zero)
                {
                    Marshal.DestroyStructure(fileInfoPointer,
                        typeof(WinTrustFileInfo));
                    Marshal.FreeCoTaskMem(fileInfoPointer);
                }
            }
        }
    }

    internal static class ReleaseVersion
    {
        internal static string Normalize(string value)
        {
            Version core;
            string[] label;
            if (!TryParse(value, out core, out label)) return null;
            string text = CoreText(core);
            return label.Length == 0 ? text : text + "-" + string.Join(".", label);
        }

        internal static string Core(string value)
        {
            Version core;
            string[] label;
            return TryParse(value, out core, out label) ? CoreText(core) : null;
        }

        internal static bool IsPreRelease(string value)
        {
            Version core;
            string[] label;
            return TryParse(value, out core, out label) && label.Length > 0;
        }

        internal static bool IsNewer(string candidate, string reference)
        {
            int order;
            return TryCompare(candidate, reference, out order) && order > 0;
        }

        internal static bool TryCompare(string left, string right, out int order)
        {
            order = 0;
            Version leftCore;
            Version rightCore;
            string[] leftLabel;
            string[] rightLabel;
            if (!TryParse(left, out leftCore, out leftLabel) ||
                !TryParse(right, out rightCore, out rightLabel))
            {
                return false;
            }

            order = leftCore.CompareTo(rightCore);
            if (order == 0) order = CompareLabels(leftLabel, rightLabel);
            return true;
        }

        private static int CompareLabels(string[] left, string[] right)
        {
            if (left.Length == 0 || right.Length == 0)
            {
                return right.Length.CompareTo(left.Length);
            }

            for (int i = 0; i < Math.Min(left.Length, right.Length); i++)
            {
                int a;
                int b;
                bool leftNumeric = int.TryParse(left[i], out a);
                bool rightNumeric = int.TryParse(right[i], out b);
                int order = leftNumeric && rightNumeric
                    ? a.CompareTo(b)
                    : leftNumeric != rightNumeric
                        ? (leftNumeric ? -1 : 1)
                        : string.CompareOrdinal(left[i], right[i]);
                if (order != 0) return order;
            }

            return left.Length.CompareTo(right.Length);
        }

        private static string CoreText(Version core)
        {
            return core.Major + "." + core.Minor + "." + core.Build;
        }

        private static bool TryParse(string value, out Version core, out string[] label)
        {
            core = null;
            label = new string[0];
            string text = ReleaseSecurity.NormalizeVersionField(value).TrimStart('v', 'V');
            int metadata = text.IndexOf('+');
            if (metadata >= 0) text = text.Substring(0, metadata);
            int dash = text.IndexOf('-');
            Version parsed;
            if (!Version.TryParse(dash < 0 ? text : text.Substring(0, dash), out parsed))
            {
                return false;
            }

            if (dash >= 0)
            {
                label = text.Substring(dash + 1).ToLowerInvariant().Split('.');
                foreach (string part in label)
                {
                    if (part.Length == 0 || part.Length > 16) return false;
                    foreach (char c in part)
                    {
                        if ((c < '0' || c > '9') && (c < 'a' || c > 'z')) return false;
                    }
                }
                if (label.Length > 5) return false;
            }

            core = new Version(parsed.Major, parsed.Minor, Math.Max(parsed.Build, 0));
            return true;
        }
    }
}
