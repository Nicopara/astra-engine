using System;
using System.Collections.Generic;
using System.Diagnostics;
using Godot;

namespace Astra.Audio;

/// <summary>
/// Runtime acoustic raytracing and spatial playback engine backed by Vercidium Audio and OpenAL Soft.
/// Supports fully dynamic block/voxel/mesh geometry with zero baking.
/// </summary>
public sealed class AstraAudioEngine : IDisposable
{
    private readonly object _sync = new();
    private readonly Dictionary<ulong, GeometryEntry> _geometries = new();
    private readonly List<ActiveVoice> _activeVoices = new();
    private readonly Dictionary<ulong, PersistentVoice> _persistentVoices = new();
    private readonly OpenAlPlaybackBackend _playback = new();

    private vaudio.World? _world;
    private vaudio.Emitter? _listener;
    private Vector3 _listenerPosition;
    private ulong _nextGeometryId = 1;
    private ulong _nextVoiceId = 1;
    private long _totalPlays;
    private double _lastStepUs;
    private bool _disposed;

    public bool IsInitialized => _world != null && !_disposed;
    public bool IsPlaybackActive => _playback.IsAvailable;
    public bool HrtfEnabled => _playback.HrtfEnabled;

    public void Initialize(AstraAudioWorldConfig? config = null)
    {
        ObjectDisposedException.ThrowIf(_disposed, this);

        config ??= new AstraAudioWorldConfig();

        lock (_sync)
        {
            if (_world != null)
                return;

            _world = new vaudio.World(config.WorldName, null)
            {
                CoordinateSystem = vaudio.CoordinateSystem.Godot,
                Position = GodotGeometryExtractor.ToVaudio(config.WorldCenter - config.WorldSize * 0.5f),
                Size = GodotGeometryExtractor.ToVaudio(config.WorldSize),
                Epsilon = config.Epsilon,
                MetersPerUnit = MathF.Max(0.001f, config.MetersPerUnit),
                InverseSpeedOfSound = 1.0f / MathF.Max(1.0f, config.SpeedOfSound),
                MaximumGroupedEAXCount = Math.Max(0, config.MaxGroupedReverbSlots),
                MaximumConcurrencyLevel = config.MaxConcurrency <= 0
                    ? vaudio.ThreadStatistics.BackgroundThreadCount
                    : config.MaxConcurrency,
                RenderingEnabled = false,
                OnReverbUpdated = HandleReverbUpdated,
            };

            _listener = new vaudio.Emitter
            {
                Name = "AstraListener",
                Position = new vaudio.FuncPosition(() => GodotGeometryExtractor.ToVaudio(_listenerPosition)),
                AffectsGroupedEAX = false,
                HasRelativeReverb = true,
                ReverbRayCount = 128,
                ReverbBounceCount = 4,
                OcclusionRayCount = 128,
                OcclusionBounceCount = 4,
                PermeationRayCount = 64,
                PermeationBounceCount = 2,
                OnRaytracingComplete = UpdateActiveVoiceFilters,
            };
            _world.AddEmitter(_listener);

            if (config.EnablePlayback)
                _playback.Initialize(config);
        }
    }

    public void UpdateListener(Vector3 position, Vector3 forward, Vector3 up)
    {
        if (!IsInitialized)
            return;

        _listenerPosition = position;
        _playback.UpdateListener(position, forward, up);
    }

    public void Step()
    {
        if (!IsInitialized)
            return;

        long t0 = Stopwatch.GetTimestamp();
        lock (_sync)
        {
            if (_world == null)
                return;

            _world.Update();
            CleanupFinishedVoices();
            _playback.ProcessContext();
        }
        _lastStepUs = (Stopwatch.GetTimestamp() - t0) * 1_000_000.0 / Stopwatch.Frequency;
    }

    public void WaitForRaytracing()
    {
        lock (_sync)
        {
            _world?.Wait();
        }
    }

    public AstraAudioGeometryHandle AddBox(
        Vector3 center,
        Vector3 size,
        Basis rotation,
        AstraAudioMaterial material)
    {
        EnsureInitialized();
        if (material == AstraAudioMaterial.Air)
            return AstraAudioGeometryHandle.Invalid;

        var prism = GodotGeometryExtractor.CreateBox(center, size, rotation, material);
        return RegisterPrimitives([prism]);
    }

    public AstraAudioGeometryHandle AddVoxelChunkMesh(
        ReadOnlySpan<Vector3> triangleVertices,
        Transform3D transform,
        AstraAudioMaterial material)
    {
        EnsureInitialized();
        if (material == AstraAudioMaterial.Air)
            return AstraAudioGeometryHandle.Invalid;

        var mesh = GodotGeometryExtractor.CreateFromTriangleVertices(triangleVertices, transform, material);
        return mesh == null ? AstraAudioGeometryHandle.Invalid : RegisterPrimitives([mesh]);
    }

    public AstraAudioGeometryHandle AddVoxelGrid(
        int width,
        int height,
        int depth,
        float voxelScale,
        Transform3D transform,
        Func<int, int, int, AstraAudioMaterial> sampler)
    {
        EnsureInitialized();
        if (width <= 0 || height <= 0 || depth <= 0)
            return AstraAudioGeometryHandle.Invalid;

        var unscaled = GodotGeometryExtractor.StripScale(transform, out _);
        var voxel = new vaudio.VoxelPrimitive(width, height, depth)
        {
            scale = MathF.Max(0.01f, voxelScale),
            transform = GodotGeometryExtractor.ToVaudio(unscaled),
            material = vaudio.MaterialType.Rock,
        };

        for (int x = 0; x < width; x++)
        {
            for (int y = 0; y < height; y++)
            {
                for (int z = 0; z < depth; z++)
                {
                    voxel[x, y, z] = AstraAudioMaterialMap.ToVaudio(sampler(x, y, z));
                }
            }
        }
        voxel.SetDataDirty();
        return RegisterPrimitives([voxel]);
    }

    public bool SetVoxel(
        AstraAudioGeometryHandle handle,
        int x,
        int y,
        int z,
        AstraAudioMaterial material,
        bool commitImmediately = true)
    {
        lock (_sync)
        {
            if (!_geometries.TryGetValue(handle.Id, out var entry))
                return false;

            foreach (var prim in entry.Primitives)
            {
                if (prim is vaudio.VoxelPrimitive voxel)
                {
                    voxel[x, y, z] = AstraAudioMaterialMap.ToVaudio(material);
                    if (commitImmediately)
                        voxel.SetDataDirty();
                    return true;
                }
            }
            return false;
        }
    }

    public AstraAudioGeometryHandle AddGodotCollider(
        Node node,
        AstraAudioMaterial material = AstraAudioMaterial.Stone,
        bool recursive = true)
    {
        EnsureInitialized();
        var prims = GodotGeometryExtractor.ExtractFromNodeTree(node, material, recursive);
        return prims.Count == 0 ? AstraAudioGeometryHandle.Invalid : RegisterPrimitives(prims);
    }

    public bool UpdateGeometryTransform(AstraAudioGeometryHandle handle, Transform3D transform)
    {
        lock (_sync)
        {
            if (!_geometries.TryGetValue(handle.Id, out var entry))
                return false;

            var unscaled = GodotGeometryExtractor.StripScale(transform, out _);
            var unscaledMat = GodotGeometryExtractor.ToVaudio(unscaled);
            var fullMat = GodotGeometryExtractor.ToVaudio(transform);

            foreach (var prim in entry.Primitives)
            {
                switch (prim)
                {
                    case vaudio.PrismPrimitive prism:
                        prism.transform = unscaledMat;
                        break;
                    case vaudio.VoxelPrimitive voxel:
                        voxel.transform = unscaledMat;
                        break;
                    case vaudio.MeshPrimitive mesh:
                        mesh.transform = fullMat;
                        break;
                    case vaudio.SpherePrimitive sphere:
                        sphere.center = GodotGeometryExtractor.ToVaudio(transform.Origin);
                        break;
                    case vaudio.CapsulePrimitive capsule:
                        capsule.transform = unscaledMat;
                        break;
                }
            }
            return true;
        }
    }

    public bool RemoveGeometry(AstraAudioGeometryHandle handle)
    {
        if (!handle.IsValid)
            return false;

        lock (_sync)
        {
            if (!_geometries.Remove(handle.Id, out var entry) || _world == null)
                return false;

            foreach (var prim in entry.Primitives)
            {
                _world.RemovePrimitive(prim);
                if (prim is vaudio.MeshPrimitive mesh)
                    mesh.DisposeBuffer();
            }
            return true;
        }
    }

    public bool PlayOneShot(
        AudioStream stream,
        Vector3 position,
        float volumeDb = 0.0f,
        float pitchScale = 1.0f,
        float referenceDistance = 2.0f,
        float maxDistance = 32.0f)
    {
        if (!IsInitialized || !_playback.IsAvailable || stream == null)
            return false;

        uint buffer = _playback.GetOrCreateStreamBuffer(stream);
        if (buffer == 0)
            return false;

        return PlayBufferOneShot(buffer, position, volumeDb, pitchScale, referenceDistance, maxDistance);
    }

    public bool PlayOneShotPcm(
        ReadOnlySpan<short> pcm16Mono,
        int sampleRate,
        Vector3 position,
        float volumeDb = 0.0f,
        float pitchScale = 1.0f,
        float referenceDistance = 2.0f,
        float maxDistance = 32.0f)
    {
        if (!IsInitialized || !_playback.IsAvailable)
            return false;

        uint buffer = _playback.CreatePcmBuffer(pcm16Mono, sampleRate);
        if (buffer == 0)
            return false;

        return PlayBufferOneShot(buffer, position, volumeDb, pitchScale, referenceDistance, maxDistance);
    }

    /// <summary>
    /// Synchronously evaluates live raytraced muffling between the current listener and
    /// <paramref name="sourcePosition"/>. Intended for diagnostics, tests, or low-rate queries.
    /// </summary>
    public AstraAudioMuffling QueryMuffling(Vector3 sourcePosition, bool waitForRaytrace = true)
    {
        EnsureInitialized();

        vaudio.Emitter probe;
        lock (_sync)
        {
            if (_world == null || _listener == null)
                return new AstraAudioMuffling(1f, 1f, false);

            probe = new vaudio.Emitter
            {
                Name = "AstraProbe",
                Position = GodotGeometryExtractor.ToVaudio(sourcePosition),
                AffectsGroupedEAX = false,
            };

            _world.AddEmitter(probe);
            _listener.AddTarget(probe);

            if (waitForRaytrace)
            {
                for (int attempt = 0; attempt < 3; attempt++)
                {
                    _world.Update();
                    _world.Wait();
                    if (_listener.HasRaytracedTarget(probe))
                        break;
                }
            }

            bool raytraced = _listener.HasRaytracedTarget(probe);
            var filter = _listener.GetTargetFilter(probe);
            _listener.RemoveTarget(probe);
            _world.RemoveEmitter(probe);

            return new AstraAudioMuffling(filter.GainLF, filter.GainHF, raytraced);
        }
    }

    public AstraAudioStats GetStats()
    {
        lock (_sync)
        {
            return new AstraAudioStats(
                IsInitialized: IsInitialized,
                IsPlaybackActive: _playback.IsAvailable,
                HrtfEnabled: _playback.HrtfEnabled,
                ActiveGeometryCount: _geometries.Count,
                ActiveSourceCount: _activeVoices.Count + _persistentVoices.Count,
                TotalPlays: _totalPlays,
                LastRaytraceUpdateUs: _lastStepUs,
                LastRaytraceTimeMs: _world?.RaytracingTime ?? 0.0);
        }
    }

    public AstraAudioVoiceHandle CreateVoice(
        AudioStream? stream,
        Vector3 position,
        bool looping = true,
        float volumeDb = 0.0f,
        float pitchScale = 1.0f,
        float referenceDistance = 1.0f,
        float maxDistance = 80.0f)
    {
        if (!IsInitialized || !_playback.IsAvailable)
            return AstraAudioVoiceHandle.Invalid;

        uint buffer = stream != null ? _playback.GetOrCreateStreamBuffer(stream) : 0;
        return CreateVoiceFromBuffer(buffer, position, looping, volumeDb, pitchScale, referenceDistance, maxDistance);
    }

    public AstraAudioVoiceHandle CreateVoicePcm(
        ReadOnlySpan<short> pcm16Mono,
        int sampleRate,
        Vector3 position,
        bool looping = true,
        float volumeDb = 0.0f,
        float pitchScale = 1.0f,
        float referenceDistance = 1.0f,
        float maxDistance = 80.0f)
    {
        if (!IsInitialized || !_playback.IsAvailable)
            return AstraAudioVoiceHandle.Invalid;

        uint buffer = _playback.CreatePcmBuffer(pcm16Mono, sampleRate);
        return buffer == 0
            ? AstraAudioVoiceHandle.Invalid
            : CreateVoiceFromBuffer(buffer, position, looping, volumeDb, pitchScale, referenceDistance, maxDistance);
    }

    public bool SetVoiceStream(AstraAudioVoiceHandle handle, AudioStream? stream, bool looping = true)
    {
        if (!handle.IsValid || !IsInitialized || !_playback.IsAvailable)
            return false;

        uint buffer = stream != null ? _playback.GetOrCreateStreamBuffer(stream) : 0;
        lock (_sync)
        {
            if (!_persistentVoices.TryGetValue(handle.Id, out var voice))
                return false;

            voice.Looping = looping;
            _playback.SetSourceBuffer(voice.AlSource, buffer, looping);
            return true;
        }
    }

    public bool UpdateVoice(
        AstraAudioVoiceHandle handle,
        Vector3 position,
        float volumeDb,
        float pitchScale,
        float maxDistance)
    {
        if (!handle.IsValid || !IsInitialized)
            return false;

        lock (_sync)
        {
            if (!_persistentVoices.TryGetValue(handle.Id, out var voice))
                return false;

            voice.CurrentPosition = position;
            _playback.UpdateSourceTransformAndParams(
                voice.AlSource,
                position,
                Mathf.DbToLinear(volumeDb),
                pitchScale,
                maxDistance);
            return true;
        }
    }

    public bool PlayVoice(AstraAudioVoiceHandle handle)
    {
        if (!handle.IsValid || !IsInitialized || !_playback.IsAvailable)
            return false;

        lock (_sync)
        {
            if (!_persistentVoices.TryGetValue(handle.Id, out var voice))
                return false;

            _playback.PlaySource(voice.AlSource);
            _totalPlays++;
            return true;
        }
    }

    public bool StopVoice(AstraAudioVoiceHandle handle)
    {
        if (!handle.IsValid || !IsInitialized || !_playback.IsAvailable)
            return false;

        lock (_sync)
        {
            if (!_persistentVoices.TryGetValue(handle.Id, out var voice))
                return false;

            _playback.StopSource(voice.AlSource);
            return true;
        }
    }

    public bool IsVoicePlaying(AstraAudioVoiceHandle handle)
    {
        if (!handle.IsValid || !IsInitialized || !_playback.IsAvailable)
            return false;

        lock (_sync)
        {
            return _persistentVoices.TryGetValue(handle.Id, out var voice)
                && _playback.IsSourcePlaying(voice.AlSource);
        }
    }

    public bool DestroyVoice(AstraAudioVoiceHandle handle)
    {
        if (!handle.IsValid)
            return false;

        lock (_sync)
        {
            if (!_persistentVoices.Remove(handle.Id, out var voice))
                return false;

            _listener?.RemoveTarget(voice.Emitter);
            _world?.RemoveEmitter(voice.Emitter);
            voice.AlSource.Dispose();
            return true;
        }
    }

    private AstraAudioVoiceHandle CreateVoiceFromBuffer(
        uint buffer,
        Vector3 position,
        bool looping,
        float volumeDb,
        float pitchScale,
        float referenceDistance,
        float maxDistance)
    {
        lock (_sync)
        {
            if (_world == null || _listener == null)
                return AstraAudioVoiceHandle.Invalid;

            ulong id = _nextVoiceId++;
            var voice = new PersistentVoice(id, position, looping);
            var emitter = new vaudio.Emitter
            {
                Name = $"PersistentVoice_{id}",
                Position = new vaudio.FuncPosition(() => GodotGeometryExtractor.ToVaudio(voice.CurrentPosition)),
                AffectsGroupedEAX = false,
            };

            var alSource = _playback.CreatePersistentSource(
                buffer,
                position,
                looping,
                Mathf.DbToLinear(volumeDb),
                pitchScale,
                referenceDistance,
                maxDistance);

            if (alSource == null)
                return AstraAudioVoiceHandle.Invalid;

            voice.Emitter = emitter;
            voice.AlSource = alSource;
            _world.AddEmitter(emitter);
            _listener.AddTarget(emitter);
            _persistentVoices.Add(id, voice);
            return new AstraAudioVoiceHandle(id);
        }
    }

    private bool PlayBufferOneShot(
        uint buffer,
        Vector3 position,
        float volumeDb,
        float pitchScale,
        float referenceDistance,
        float maxDistance)
    {
        lock (_sync)
        {
            if (_world == null || _listener == null)
                return false;

            var emitter = new vaudio.Emitter
            {
                Name = $"OneShot_{_totalPlays}",
                Position = GodotGeometryExtractor.ToVaudio(position),
                AffectsGroupedEAX = false,
                RefreshDistanceThreshold = float.MaxValue, // Freeze one-shot raytrace at spawn point
            };

            _world.AddEmitter(emitter);
            _listener.AddTarget(emitter);

            float gainLinear = Mathf.DbToLinear(volumeDb);
            var alSource = _playback.SpawnOneShot(
                buffer,
                position,
                gainLinear,
                pitchScale,
                referenceDistance,
                maxDistance,
                1.0f,
                1.0f);

            if (alSource == null)
            {
                _listener.RemoveTarget(emitter);
                _world.RemoveEmitter(emitter);
                return false;
            }

            _activeVoices.Add(new ActiveVoice(emitter, alSource));
            _totalPlays++;
            return true;
        }
    }

    private void UpdateActiveVoiceFilters()
    {
        if (_listener == null)
            return;

        for (int i = 0; i < _activeVoices.Count; i++)
        {
            var voice = _activeVoices[i];
            if (_listener.HasRaytracedTarget(voice.Emitter))
            {
                var filter = _listener.GetTargetFilter(voice.Emitter);
                _playback.UpdateSourceFilter(voice.AlSource, filter.GainLF, filter.GainHF);
            }
        }

        foreach (var voice in _persistentVoices.Values)
        {
            if (_listener.HasRaytracedTarget(voice.Emitter))
            {
                var filter = _listener.GetTargetFilter(voice.Emitter);
                _playback.UpdateSourceFilter(voice.AlSource, filter.GainLF, filter.GainHF);
            }
        }
    }

    private void HandleReverbUpdated()
    {
        if (_listener?.EAX != null)
            _playback.ApplyListenerReverb(_listener.EAX);
    }

    private void CleanupFinishedVoices()
    {
        for (int i = _activeVoices.Count - 1; i >= 0; i--)
        {
            var voice = _activeVoices[i];
            if (_playback.IsSourceFinished(voice.AlSource))
            {
                _listener?.RemoveTarget(voice.Emitter);
                _world?.RemoveEmitter(voice.Emitter);
                voice.AlSource.Dispose();
                _activeVoices.RemoveAt(i);
            }
        }
    }

    private AstraAudioGeometryHandle RegisterPrimitives(List<vaudio.Primitive> primitives)
    {
        lock (_sync)
        {
            if (_world == null)
                return AstraAudioGeometryHandle.Invalid;

            ulong id = _nextGeometryId++;
            var entry = new GeometryEntry(primitives);
            _geometries.Add(id, entry);
            foreach (var prim in primitives)
                _world.AddPrimitive(prim);

            return new AstraAudioGeometryHandle(id);
        }
    }

    private void EnsureInitialized()
    {
        ObjectDisposedException.ThrowIf(_disposed, this);
        if (_world == null)
            throw new InvalidOperationException("AstraAudioEngine must be initialized before use.");
    }

    public void Dispose()
    {
        if (_disposed)
            return;

        _disposed = true;
        lock (_sync)
        {
            foreach (var voice in _activeVoices)
            {
                _listener?.RemoveTarget(voice.Emitter);
                _world?.RemoveEmitter(voice.Emitter);
                voice.AlSource.Dispose();
            }
            _activeVoices.Clear();

            foreach (var voice in _persistentVoices.Values)
            {
                _listener?.RemoveTarget(voice.Emitter);
                _world?.RemoveEmitter(voice.Emitter);
                voice.AlSource.Dispose();
            }
            _persistentVoices.Clear();

            foreach (var entry in _geometries.Values)
            {
                foreach (var prim in entry.Primitives)
                {
                    _world?.RemovePrimitive(prim);
                    if (prim is vaudio.MeshPrimitive mesh)
                        mesh.DisposeBuffer();
                }
            }
            _geometries.Clear();

            if (_listener != null && _world != null)
            {
                _world.RemoveEmitter(_listener);
                _listener = null;
            }

            _world?.Dispose();
            _world = null;
            _playback.Dispose();
        }
    }

    private sealed class GeometryEntry(List<vaudio.Primitive> primitives)
    {
        public List<vaudio.Primitive> Primitives { get; } = primitives;
    }

    private readonly record struct ActiveVoice(
        vaudio.Emitter Emitter,
        OpenAlPlaybackBackend.ActiveAlSource AlSource);

    private sealed class PersistentVoice(ulong id, Vector3 initialPosition, bool looping)
    {
        public ulong Id { get; } = id;
        public Vector3 CurrentPosition { get; set; } = initialPosition;
        public bool Looping { get; set; } = looping;
        public vaudio.Emitter Emitter { get; set; } = null!;
        public OpenAlPlaybackBackend.ActiveAlSource AlSource { get; set; } = null!;
    }
}
