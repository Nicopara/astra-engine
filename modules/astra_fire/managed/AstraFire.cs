using System;
using System.Runtime.InteropServices;

namespace Astra.Fire
{
    [StructLayout(LayoutKind.Sequential)]
    public struct FireTelemetry
    {
        public uint TotalCells;
        public uint HeatingCells;
        public uint BurningCells;
        public uint SmolderingCells;
        public uint ExtinguishedCells;
        public uint FluidExtinguishHits;
        public uint FluidFuelIgnitions;
        public uint EmberIgnitions;
        public double StepUs;
    }

    internal static unsafe class AstraFireNative
    {
        private static readonly bool _available;
        private static readonly delegate* unmanaged[Cdecl]<uint> _abiVersion;
        private static readonly delegate* unmanaged[Cdecl]<byte*, float, float, float, float, float, byte, uint> _regCell;
        private static readonly delegate* unmanaged[Cdecl]<uint, int> _unregCell;
        private static readonly delegate* unmanaged[Cdecl]<float, float, float, float, float, uint> _igniteRadius;
        private static readonly delegate* unmanaged[Cdecl]<float, float, float, float, float, float, uint> _extRadius;
        private static readonly delegate* unmanaged[Cdecl]<double, void> _step;
        private static readonly delegate* unmanaged[Cdecl]<FireTelemetry*, int> _getTelemetry;

        public static bool IsAvailable => _available;

        static AstraFireNative()
        {
            if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_FIRE_ABI") == "1") return;
            try
            {
                IntPtr h = NativeLibrary.GetMainProgramHandle();
                if (NativeLibrary.TryGetExport(h, "astra_fire_abi_version", out IntPtr pVer) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_register_cell", out IntPtr pReg) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_unregister_cell", out IntPtr pUnreg) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_ignite_radius", out IntPtr pIgn) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_extinguish_radius", out IntPtr pExt) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_step", out IntPtr pStep) &&
                    NativeLibrary.TryGetExport(h, "astra_fire_get_telemetry", out IntPtr pTel))
                {
                    _abiVersion = (delegate* unmanaged[Cdecl]<uint>)pVer;
                    _regCell = (delegate* unmanaged[Cdecl]<byte*, float, float, float, float, float, byte, uint>)pReg;
                    _unregCell = (delegate* unmanaged[Cdecl]<uint, int>)pUnreg;
                    _igniteRadius = (delegate* unmanaged[Cdecl]<float, float, float, float, float, uint>)pIgn;
                    _extRadius = (delegate* unmanaged[Cdecl]<float, float, float, float, float, float, uint>)pExt;
                    _step = (delegate* unmanaged[Cdecl]<double, void>)pStep;
                    _getTelemetry = (delegate* unmanaged[Cdecl]<FireTelemetry*, int>)pTel;
                    _available = _abiVersion() == 1u;
                }
            }
            catch { _available = false; }
        }

        public static uint RegisterCell(string name, float x, float y, float z, float radius, float fuel, bool startLit)
        {
            byte[] utf8 = System.Text.Encoding.UTF8.GetBytes((name ?? "cell") + "\0");
            fixed (byte* p = utf8) return _regCell(p, x, y, z, radius, fuel, startLit ? (byte)1 : (byte)0);
        }

        public static bool UnregisterCell(uint id) => _unregCell(id) != 0;
        public static uint IgniteRadius(float x, float y, float z, float radius, float heat) => _igniteRadius(x, y, z, radius, heat);
        public static uint ExtinguishRadius(float x, float y, float z, float radius, float cool, float moist) => _extRadius(x, y, z, radius, cool, moist);
        public static void Step(double dt) => _step(dt);
        public static FireTelemetry GetTelemetry() { FireTelemetry t = default; _getTelemetry(&t); return t; }
    }

    public static class AstraFire
    {
        private static uint _fbNextId = 1;
        private static uint _fbTotal;
        private static uint _fbBurning;

        public static bool UsingNativeAbi => AstraFireNative.IsAvailable;

        public static uint RegisterCell(string name, float x, float y, float z, float radius = 1.25f, float fuel = 100f, bool startLit = false)
        {
            if (AstraFireNative.IsAvailable) return AstraFireNative.RegisterCell(name, x, y, z, radius, fuel, startLit);
            _fbTotal++;
            if (startLit) _fbBurning++;
            return System.Threading.Interlocked.Increment(ref _fbNextId);
        }

        public static bool UnregisterCell(uint id) => AstraFireNative.IsAvailable ? AstraFireNative.UnregisterCell(id) : true;

        public static uint IgniteRadius(float x, float y, float z, float radius = 2.0f, float heatBoost = 350f)
        {
            if (AstraFireNative.IsAvailable) return AstraFireNative.IgniteRadius(x, y, z, radius, heatBoost);
            _fbBurning = Math.Min(_fbTotal, _fbBurning + 1);
            return 1;
        }

        public static uint ExtinguishRadius(float x, float y, float z, float radius = 2.0f, float cooling = 400f, float moisture = 0.6f)
        {
            if (AstraFireNative.IsAvailable) return AstraFireNative.ExtinguishRadius(x, y, z, radius, cooling, moisture);
            if (_fbBurning > 0) _fbBurning--;
            return 1;
        }

        public static void Step(double dt) { if (AstraFireNative.IsAvailable) AstraFireNative.Step(dt); }

        public static FireTelemetry GetTelemetry()
        {
            if (AstraFireNative.IsAvailable) return AstraFireNative.GetTelemetry();
            return new FireTelemetry { TotalCells = _fbTotal, BurningCells = _fbBurning };
        }
    }
}
