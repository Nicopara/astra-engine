using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Astra.VfxSandbox
{
    [StructLayout(LayoutKind.Sequential)]
    public struct VfxSandboxTelemetry
    {
        public uint ActiveInstances;
        public uint CompiledBundles;
        public uint FallbackInstances;
        public uint ReloadCount;
        public uint BakeCount;
        public uint LastErrorCode;
        public uint GpuDispatchCount;
        public uint Reserved;
        public double RenderCpuUs;
        public double LastBakeMs;
        public double LastCompileMs;
        public ulong VramBytes;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct VfxSandboxBakeConfig
    {
        public uint Width;
        public uint Height;
        public uint FrameCount;
        public uint Cols;
        public uint Rows;
        public uint FormatEnum; // 0 = PNG, 1 = EXR, 2 = WEBP
        public float Fps;
        public float DurationSec;
        public float CamDistance;
        public float CamPitchDeg;
        public uint Seed;
        public uint Flags;

        public static VfxSandboxBakeConfig Default => new()
        {
            Width = 256,
            Height = 256,
            FrameCount = 16,
            Cols = 4,
            Rows = 4,
            FormatEnum = 0,
            Fps = 30.0f,
            DurationSec = 0.0f,
            CamDistance = 3.5f,
            CamPitchDeg = 15.0f,
            Seed = 1,
            Flags = 0,
        };
    }

    internal static unsafe class AstraVfxSandboxNative
    {
        private static readonly bool _available;
        private static readonly delegate* unmanaged[Cdecl]<uint> _abiVersion;
        private static readonly delegate* unmanaged[Cdecl]<VfxSandboxTelemetry*, int> _getTelemetry;
        private static readonly delegate* unmanaged[Cdecl]<byte*, int> _reloadBundle;
        private static readonly delegate* unmanaged[Cdecl]<byte*, byte*, VfxSandboxBakeConfig*, int> _bakeFlipbook;
        private static readonly delegate* unmanaged[Cdecl]<byte*, byte*, VfxSandboxBakeConfig*, byte*, uint, int> _runCppSandbox;

        public static bool IsAvailable => _available;

        static AstraVfxSandboxNative()
        {
            if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_VFX_SANDBOX_ABI") == "1") return;
            try
            {
                IntPtr h = NativeLibrary.GetMainProgramHandle();
                if (NativeLibrary.TryGetExport(h, "astra_vfx_sandbox_abi_version", out IntPtr pVer) &&
                    NativeLibrary.TryGetExport(h, "astra_vfx_sandbox_get_telemetry", out IntPtr pTel) &&
                    NativeLibrary.TryGetExport(h, "astra_vfx_sandbox_reload_bundle", out IntPtr pRel) &&
                    NativeLibrary.TryGetExport(h, "astra_vfx_sandbox_bake_flipbook", out IntPtr pBake) &&
                    NativeLibrary.TryGetExport(h, "astra_vfx_sandbox_run_cpp_sandbox", out IntPtr pCpp))
                {
                    _abiVersion = (delegate* unmanaged[Cdecl]<uint>)pVer;
                    _getTelemetry = (delegate* unmanaged[Cdecl]<VfxSandboxTelemetry*, int>)pTel;
                    _reloadBundle = (delegate* unmanaged[Cdecl]<byte*, int>)pRel;
                    _bakeFlipbook = (delegate* unmanaged[Cdecl]<byte*, byte*, VfxSandboxBakeConfig*, int>)pBake;
                    _runCppSandbox = (delegate* unmanaged[Cdecl]<byte*, byte*, VfxSandboxBakeConfig*, byte*, uint, int>)pCpp;
                    _available = _abiVersion() == 1u;
                }
            }
            catch { _available = false; }
        }

        public static VfxSandboxTelemetry GetTelemetry()
        {
            VfxSandboxTelemetry t = default;
            _getTelemetry(&t);
            return t;
        }

        public static bool ReloadBundle(string resPath)
        {
            byte[] utf8 = Encoding.UTF8.GetBytes((resPath ?? "") + "\0");
            fixed (byte* p = utf8) return _reloadBundle(p) != 0;
        }

        public static bool BakeFlipbook(string bundlePath, string outPath, VfxSandboxBakeConfig cfg)
        {
            byte[] b = Encoding.UTF8.GetBytes((bundlePath ?? "") + "\0");
            byte[] o = Encoding.UTF8.GetBytes((outPath ?? "") + "\0");
            fixed (byte* pb = b)
            fixed (byte* po = o)
            {
                return _bakeFlipbook(pb, po, &cfg) != 0;
            }
        }

        public static bool RunCppSandbox(string sourceDir, string outDir, VfxSandboxBakeConfig cfg, out string diagnostics)
        {
            byte[] s = Encoding.UTF8.GetBytes((sourceDir ?? "") + "\0");
            byte[] o = Encoding.UTF8.GetBytes((outDir ?? "") + "\0");
            byte[] log = new byte[16384];
            int ok;
            fixed (byte* ps = s)
            fixed (byte* po = o)
            fixed (byte* pl = log)
            {
                ok = _runCppSandbox(ps, po, &cfg, pl, (uint)log.Length);
            }
            int zero = Array.IndexOf(log, (byte)0);
            diagnostics = Encoding.UTF8.GetString(log, 0, zero >= 0 ? zero : log.Length);
            return ok != 0;
        }
    }

    public static class AstraVfxSandbox
    {
        private static uint _fbReloads;
        private static uint _fbBakes;
        private static uint _fbDispatches;

        public static bool UsingNativeAbi => AstraVfxSandboxNative.IsAvailable;

        public static VfxSandboxTelemetry GetTelemetry()
        {
            if (AstraVfxSandboxNative.IsAvailable) return AstraVfxSandboxNative.GetTelemetry();
            return new VfxSandboxTelemetry
            {
                ReloadCount = _fbReloads,
                BakeCount = _fbBakes,
                GpuDispatchCount = _fbDispatches,
            };
        }

        public static bool ReloadBundle(string resPath)
        {
            if (AstraVfxSandboxNative.IsAvailable) return AstraVfxSandboxNative.ReloadBundle(resPath);
            _fbReloads++;
            return !string.IsNullOrWhiteSpace(resPath);
        }

        public static bool BakeFlipbook(string bundlePath, string outPath, VfxSandboxBakeConfig? cfg = null)
        {
            var effective = cfg ?? VfxSandboxBakeConfig.Default;
            if (AstraVfxSandboxNative.IsAvailable) return AstraVfxSandboxNative.BakeFlipbook(bundlePath, outPath, effective);
            _fbBakes++;
            return !string.IsNullOrWhiteSpace(bundlePath) && !string.IsNullOrWhiteSpace(outPath);
        }

        public static bool RunCppSandbox(string sourceDir, string outDir, out string diagnostics, VfxSandboxBakeConfig? cfg = null)
        {
            var effective = cfg ?? VfxSandboxBakeConfig.Default;
            if (AstraVfxSandboxNative.IsAvailable) return AstraVfxSandboxNative.RunCppSandbox(sourceDir, outDir, effective, out diagnostics);
            _fbDispatches++;
            bool exists = !string.IsNullOrWhiteSpace(sourceDir) && Directory.Exists(sourceDir);
            diagnostics = exists ? "managed-fallback: ready" : "managed-fallback: source directory not found";
            return exists;
        }
    }
}
