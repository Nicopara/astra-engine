using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace Astra.Particles
{
    [Flags]
    public enum ParticleBehaviorFlags : uint
    {
        None = 0,
        SpawnRate = 1u << 0,
        SpawnBurst = 1u << 1,
        SpawnDistance = 1u << 2,
        ForceGravity = 1u << 3,
        ForceWind = 1u << 4,
        ForceTurbulence = 1u << 5,
        ForceVortex = 1u << 6,
        ForceAttractor = 1u << 7,
        ForceDrag = 1u << 8,
        CollidePlane = 1u << 9,
        CollidePhysX = 1u << 10,
        SubEmitterDeath = 1u << 11,
        SubEmitterCollide = 1u << 12,
        TrailRibbon = 1u << 13,
        ColorOverLife = 1u << 14,
        SizeOverLife = 1u << 15,
        FlipbookAtlas = 1u << 16,
        SoftParticles = 1u << 17,
        GpuCompute = 1u << 18,
    }

    public enum ParticleQualityTier : uint
    {
        Low = 0,
        Medium = 1,
        High = 2,
        Epic = 3,
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct ParticleTelemetry
    {
        public uint ActiveEmitters;
        public uint ActiveParticles;
        public uint TotalCapacity;
        public uint CulledEmitters;
        public uint GpuEmitters;
        public uint CollisionEvents;
        public uint SubEmitterSpawns;
        public uint QualityTier;
        public double CpuSimUs;
        public double GpuSimUs;
        public double SpawnUs;
        public double ForceUs;
        public double CollideUs;
        public double RenderSyncUs;
        public ulong MemoryBytes;
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct ParticleEmitterAuditPod
    {
        public uint EmitterId;
        public uint ActiveParticles;
        public uint MaxParticles;
        public uint BehaviorMask;
        public uint RenderMode;
        public uint SignificanceTier;
        public byte Active;
        public byte Paused;
        public byte Muted;
        public byte Solo;
        public byte Culled;
        public byte GpuActive;
        public ushort Reserved;
        public double SpawnUs;
        public double ForceUs;
        public double CollideUs;
        public double RenderUs;
        public double TotalUs;
        public ulong MemoryBytes;
        public fixed byte Name[64];
    }

    public sealed class ParticleEmitterAuditInfo
    {
        public uint EmitterId { get; set; }
        public string Name { get; set; } = string.Empty;
        public uint ActiveParticles { get; set; }
        public uint MaxParticles { get; set; }
        public ParticleBehaviorFlags Behaviors { get; set; }
        public uint RenderMode { get; set; }
        public uint SignificanceTier { get; set; }
        public bool Active { get; set; }
        public bool Paused { get; set; }
        public bool Muted { get; set; }
        public bool Solo { get; set; }
        public bool Culled { get; set; }
        public bool GpuActive { get; set; }
        public double SpawnUs { get; set; }
        public double ForceUs { get; set; }
        public double CollideUs { get; set; }
        public double RenderUs { get; set; }
        public double TotalUs { get; set; }
        public ulong MemoryBytes { get; set; }
    }

    /// <summary>
    /// Per-emitter timing sample. Step and render values are microseconds: the last sample and a
    /// smoothed average. Zero means no sample yet or, for render, no indirect GPU draw submission.
    /// </summary>
    public sealed class ParticleEmitterTimingInfo
    {
        public uint Id { get; set; }
        public uint Particles { get; set; }
        public ulong LastStepUs { get; set; }
        public double AvgStepUs { get; set; }
        public ulong LastRenderUs { get; set; }
        public double AvgRenderUs { get; set; }
    }

    internal static unsafe class AstraParticlesNative
    {
        private static readonly bool _available;
        private static readonly delegate* unmanaged[Cdecl]<uint> _abiVersion;
        private static readonly delegate* unmanaged[Cdecl]<byte*, uint, uint, float, uint> _createEmitter;
        private static readonly delegate* unmanaged[Cdecl]<uint, int> _destroyEmitter;
        private static readonly delegate* unmanaged[Cdecl]<uint, uint, float, float, float, int> _emitBurst;
        private static readonly delegate* unmanaged[Cdecl]<uint, byte, byte, byte, byte, int> _setFlags;
        private static readonly delegate* unmanaged[Cdecl]<double, void> _step;
        private static readonly delegate* unmanaged[Cdecl]<uint, void> _setQualityTier;
        private static readonly delegate* unmanaged[Cdecl]<float, float, float, void> _setWind;
        private static readonly delegate* unmanaged[Cdecl]<ParticleTelemetry*, int> _getTelemetry;
        private static readonly delegate* unmanaged[Cdecl]<ParticleEmitterAuditPod*, uint, uint> _getAudits;

        public static bool IsAvailable => _available;

        static AstraParticlesNative()
        {
            if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_PARTICLES_ABI") == "1")
            {
                return;
            }
            try
            {
                IntPtr handle = NativeLibrary.GetMainProgramHandle();
                if (NativeLibrary.TryGetExport(handle, "astra_particles_abi_version", out IntPtr pVer) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_create_emitter", out IntPtr pCreate) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_destroy_emitter", out IntPtr pDestroy) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_emit_burst", out IntPtr pBurst) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_set_emitter_flags", out IntPtr pFlags) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_step", out IntPtr pStep) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_set_quality_tier", out IntPtr pTier) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_set_wind", out IntPtr pWind) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_get_telemetry", out IntPtr pTelem) &&
                    NativeLibrary.TryGetExport(handle, "astra_particles_get_emitter_audits", out IntPtr pAudits))
                {
                    _abiVersion = (delegate* unmanaged[Cdecl]<uint>)pVer;
                    _createEmitter = (delegate* unmanaged[Cdecl]<byte*, uint, uint, float, uint>)pCreate;
                    _destroyEmitter = (delegate* unmanaged[Cdecl]<uint, int>)pDestroy;
                    _emitBurst = (delegate* unmanaged[Cdecl]<uint, uint, float, float, float, int>)pBurst;
                    _setFlags = (delegate* unmanaged[Cdecl]<uint, byte, byte, byte, byte, int>)pFlags;
                    _step = (delegate* unmanaged[Cdecl]<double, void>)pStep;
                    _setQualityTier = (delegate* unmanaged[Cdecl]<uint, void>)pTier;
                    _setWind = (delegate* unmanaged[Cdecl]<float, float, float, void>)pWind;
                    _getTelemetry = (delegate* unmanaged[Cdecl]<ParticleTelemetry*, int>)pTelem;
                    _getAudits = (delegate* unmanaged[Cdecl]<ParticleEmitterAuditPod*, uint, uint>)pAudits;
                    _available = _abiVersion() == 1u;
                }
            }
            catch
            {
                _available = false;
            }
        }

        public static uint CreateEmitter(string name, uint maxParticles, ParticleBehaviorFlags behaviors, float emissionRate)
        {
            byte[] utf8 = System.Text.Encoding.UTF8.GetBytes((name ?? "emitter") + "\0");
            fixed (byte* pName = utf8)
            {
                return _createEmitter(pName, maxParticles, (uint)behaviors, emissionRate);
            }
        }

        public static bool DestroyEmitter(uint id) => _destroyEmitter(id) != 0;
        public static bool EmitBurst(uint id, uint count, float x, float y, float z) => _emitBurst(id, count, x, y, z) != 0;
        public static bool SetFlags(uint id, bool active, bool paused, bool muted, bool solo) =>
            _setFlags(id, active ? (byte)1 : (byte)0, paused ? (byte)1 : (byte)0, muted ? (byte)1 : (byte)0, solo ? (byte)1 : (byte)0) != 0;
        public static void Step(double dt) => _step(dt);
        public static void SetQualityTier(ParticleQualityTier tier) => _setQualityTier((uint)tier);
        public static void SetWind(float x, float y, float z) => _setWind(x, y, z);

        public static ParticleTelemetry GetTelemetry()
        {
            ParticleTelemetry t = default;
            _getTelemetry(&t);
            return t;
        }

        public static List<ParticleEmitterAuditInfo> GetAudits(uint maxCount = 256)
        {
            var list = new List<ParticleEmitterAuditInfo>();
            var pods = new ParticleEmitterAuditPod[maxCount];
            fixed (ParticleEmitterAuditPod* p = pods)
            {
                uint n = _getAudits(p, maxCount);
                for (uint i = 0; i < n; i++)
                {
                    string name = Marshal.PtrToStringUTF8((IntPtr)p[i].Name) ?? "emitter";
                    list.Add(new ParticleEmitterAuditInfo
                    {
                        EmitterId = p[i].EmitterId,
                        Name = name,
                        ActiveParticles = p[i].ActiveParticles,
                        MaxParticles = p[i].MaxParticles,
                        Behaviors = (ParticleBehaviorFlags)p[i].BehaviorMask,
                        RenderMode = p[i].RenderMode,
                        SignificanceTier = p[i].SignificanceTier,
                        Active = p[i].Active != 0,
                        Paused = p[i].Paused != 0,
                        Muted = p[i].Muted != 0,
                        Solo = p[i].Solo != 0,
                        Culled = p[i].Culled != 0,
                        GpuActive = p[i].GpuActive != 0,
                        SpawnUs = p[i].SpawnUs,
                        ForceUs = p[i].ForceUs,
                        CollideUs = p[i].CollideUs,
                        RenderUs = p[i].RenderUs,
                        TotalUs = p[i].TotalUs,
                        MemoryBytes = p[i].MemoryBytes,
                    });
                }
            }
            return list;
        }
    }

    public static class AstraParticles
    {
        private static readonly ConcurrentDictionary<uint, ParticleEmitterAuditInfo> _fallbackEmitters = new();
        private static uint _fallbackNextId = 1;
        private static ParticleQualityTier _fallbackTier = ParticleQualityTier.High;

        public static bool UsingNativeAbi => AstraParticlesNative.IsAvailable;

        public static uint CreateEmitter(string name, uint maxParticles = 2048, ParticleBehaviorFlags behaviors = ParticleBehaviorFlags.SpawnRate | ParticleBehaviorFlags.ForceGravity, float emissionRate = 120f)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.CreateEmitter(name, maxParticles, behaviors, emissionRate);
            }
            uint id = System.Threading.Interlocked.Increment(ref _fallbackNextId);
            _fallbackEmitters[id] = new ParticleEmitterAuditInfo
            {
                EmitterId = id,
                Name = name ?? "emitter",
                MaxParticles = maxParticles,
                Behaviors = behaviors,
                Active = true,
                GpuActive = (behaviors & ParticleBehaviorFlags.GpuCompute) != 0,
                MemoryBytes = maxParticles * 80ul,
            };
            return id;
        }

        public static bool DestroyEmitter(uint id)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.DestroyEmitter(id);
            }
            return _fallbackEmitters.TryRemove(id, out _);
        }

        public static bool EmitBurst(uint id, uint count, float x = 0f, float y = 0f, float z = 0f)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.EmitBurst(id, count, x, y, z);
            }
            if (_fallbackEmitters.TryGetValue(id, out var e) && !e.Muted)
            {
                e.ActiveParticles = Math.Min(e.MaxParticles, e.ActiveParticles + count);
                return true;
            }
            return false;
        }

        public static bool SetFlags(uint id, bool active, bool paused, bool muted, bool solo)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.SetFlags(id, active, paused, muted, solo);
            }
            if (_fallbackEmitters.TryGetValue(id, out var e))
            {
                e.Active = active;
                e.Paused = paused;
                e.Muted = muted;
                e.Solo = solo;
                return true;
            }
            return false;
        }

        public static void Step(double delta)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                AstraParticlesNative.Step(delta);
            }
        }

        public static void SetQualityTier(ParticleQualityTier tier)
        {
            _fallbackTier = tier;
            if (AstraParticlesNative.IsAvailable)
            {
                AstraParticlesNative.SetQualityTier(tier);
            }
        }

        public static void SetWind(float x, float y, float z)
        {
            if (AstraParticlesNative.IsAvailable)
            {
                AstraParticlesNative.SetWind(x, y, z);
            }
        }

        public static ParticleTelemetry GetTelemetry()
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.GetTelemetry();
            }
            var t = new ParticleTelemetry { QualityTier = (uint)_fallbackTier };
            foreach (var e in _fallbackEmitters.Values)
            {
                if (e.Active && !e.Muted) t.ActiveEmitters++;
                if (e.GpuActive) t.GpuEmitters++;
                t.ActiveParticles += e.ActiveParticles;
                t.TotalCapacity += e.MaxParticles;
                t.MemoryBytes += e.MemoryBytes;
            }
            return t;
        }

        public static List<ParticleEmitterAuditInfo> GetEmitterAudits()
        {
            if (AstraParticlesNative.IsAvailable)
            {
                return AstraParticlesNative.GetAudits();
            }
            return new List<ParticleEmitterAuditInfo>(_fallbackEmitters.Values);
        }

        private const string ServerSingletonName = "AstraParticlesServer";

        /// <summary>
        /// Last and smoothed step/render timings of every emitter. Inside the engine they are the
        /// values measured by the native simulation. Without the native ABI the managed fallback
        /// emitters are listed with zero timings, because nothing simulates them. Returns false only
        /// when the engine holds the emitters but their timings could not be read.
        /// </summary>
        public static bool TryGetEmitterTimings(out List<ParticleEmitterTimingInfo> timings)
        {
            timings = null;
            if (!AstraParticlesNative.IsAvailable)
            {
                timings = FallbackEmitterTimings();
                return true;
            }
            try
            {
                // Reads the one engine method that needs no per-field Variant marshalling.
                Godot.GodotObject server = Godot.Engine.GetSingleton(ServerSingletonName);
                if (server == null)
                {
                    return false;
                }
                string json = server.Call("get_all_emitter_timings_json").AsString();
                timings = ParseEmitterTimingsJson(json);
                return timings != null;
            }
            catch
            {
                // The Godot interop is unusable here, so the engine measurements are out of reach.
                return false;
            }
        }

        private static List<ParticleEmitterTimingInfo> ParseEmitterTimingsJson(string json)
        {
            if (string.IsNullOrEmpty(json))
            {
                return null;
            }
            try
            {
                using JsonDocument doc = JsonDocument.Parse(json);
                if (doc.RootElement.ValueKind != JsonValueKind.Array)
                {
                    return null;
                }
                var list = new List<ParticleEmitterTimingInfo>();
                foreach (JsonElement item in doc.RootElement.EnumerateArray())
                {
                    list.Add(new ParticleEmitterTimingInfo
                    {
                        Id = ReadJsonUInt32(item, "id"),
                        Particles = ReadJsonUInt32(item, "particles"),
                        LastStepUs = ReadJsonUInt64(item, "last_step_us"),
                        AvgStepUs = ReadJsonDouble(item, "avg_step_us"),
                        LastRenderUs = ReadJsonUInt64(item, "last_render_us"),
                        AvgRenderUs = ReadJsonDouble(item, "avg_render_us"),
                    });
                }
                return list;
            }
            catch (JsonException)
            {
                return null;
            }
        }

        private static uint ReadJsonUInt32(JsonElement item, string name)
        {
            return item.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.Number ? value.GetUInt32() : 0u;
        }

        private static ulong ReadJsonUInt64(JsonElement item, string name)
        {
            return item.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.Number ? value.GetUInt64() : 0ul;
        }

        private static double ReadJsonDouble(JsonElement item, string name)
        {
            return item.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.Number ? value.GetDouble() : 0.0;
        }

        private static List<ParticleEmitterTimingInfo> FallbackEmitterTimings()
        {
            var list = new List<ParticleEmitterTimingInfo>();
            foreach (ParticleEmitterAuditInfo e in _fallbackEmitters.Values)
            {
                list.Add(new ParticleEmitterTimingInfo { Id = e.EmitterId, Particles = e.ActiveParticles });
            }
            return list;
        }
    }
}
