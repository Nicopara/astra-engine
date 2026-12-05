using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using Godot;
using OpenAL;
using OpenAL.managed;

namespace Astra.Audio;

internal sealed unsafe class OpenAlPlaybackBackend : IDisposable
{
    private const int MixChunkFrames = 8192;

    private ALDevice? _device;
    private ALContext? _context;
    private ALReverbEffect? _listenerReverb;
    private ALFilter? _fullFilter;
    private readonly Dictionary<ulong, uint> _streamBuffers = new();
    private readonly List<uint> _ownedBuffers = new();

    public bool IsAvailable => _device != null && _context != null;
    public bool HrtfEnabled { get; private set; }

#pragma warning disable CA2255
    [ModuleInitializer]
#pragma warning restore CA2255
    internal static void PreloadNativeLibrary()
    {
        string libName = OperatingSystem.IsWindows()
            ? "soft_oal.dll"
            : OperatingSystem.IsMacOS()
                ? "libopenal.1.dylib"
                : "libopenal.so.1";

        string asmDir = Path.GetDirectoryName(typeof(OpenAlPlaybackBackend).Assembly.Location) ?? string.Empty;
        string exeDir = Path.GetDirectoryName(System.Environment.ProcessPath) ?? string.Empty;
        string cwd = Directory.GetCurrentDirectory();

        foreach (string dir in new[] { asmDir, exeDir, cwd })
        {
            if (string.IsNullOrEmpty(dir))
                continue;

            string candidate = Path.Combine(dir, libName);
            if (File.Exists(candidate) && NativeLibrary.TryLoad(candidate, out _))
                return;
        }
    }

    public bool Initialize(AstraAudioWorldConfig config)
    {
        if (IsAvailable)
            return true;

        try
        {
            _device = new ALDevice(string.IsNullOrEmpty(config.OutputDeviceName) ? null : config.OutputDeviceName);

            var settings = new ALContextSettings
            {
                HRTFEnabled = config.EnableHrtf,
                SampleRate = 0,
                MaximumAuxiliarySends = 1,
                MaximumMonoSources = 32,
                MaximumStereoSources = 224,
            };

            _context = new ALContext(_device, settings);
            _context.MakeCurrent();

            if (!config.EnableHrtf && _device.HasExtension("ALC_SOFT_HRTF"))
            {
                int[] attribs =
                [
                    AL.ALC_MAX_AUXILIARY_SENDS, 1,
                    AL.ALC_HRTF_SOFT, AL.ALC_FALSE,
                    0,
                ];
                AL.ResetDeviceSOFT(_device.handle, attribs);
            }

            HrtfEnabled = config.EnableHrtf;

            AL.Listenerf(AL.AL_GAIN, MathF.Max(0f, config.MasterVolume));
            AL.Listenerf(AL.AL_METERS_PER_UNIT, MathF.Max(0.001f, config.MetersPerUnit));
            AL.SpeedOfSound(MathF.Max(1f, config.SpeedOfSound));
            AL.DistanceModel((int)ALDistanceModel.InverseDistance);

            _fullFilter = new ALFilter(1f, 1f);
            _listenerReverb = new ALReverbEffect();
            AL.AuxiliaryEffectSlotf(_listenerReverb.effectSlotID, AL.AL_EFFECTSLOT_GAIN, 0f);
            return true;
        }
        catch
        {
            Dispose();
            return false;
        }
    }

    public void UpdateListener(Vector3 position, Vector3 forward, Vector3 up)
    {
        if (!IsAvailable)
            return;

        _context!.MakeCurrent();
        AL.Listenerfv(AL.AL_POSITION, [position.X, position.Y, position.Z]);
        AL.Listenerfv(AL.AL_ORIENTATION, [forward.X, forward.Y, forward.Z, up.X, up.Y, up.Z]);
    }

    public void ApplyListenerReverb(vaudio.EAXReverb eax)
    {
        if (!IsAvailable || _listenerReverb == null)
            return;

        _context!.MakeCurrent();
        _listenerReverb.gain = 1f;
        _listenerReverb.density = 0.5f; // Avoid OpenAL Soft realtime density static (issue #1229)
        _listenerReverb.diffusion = eax.Diffusion;
        _listenerReverb.gainLF = eax.GainLF;
        _listenerReverb.gainHF = eax.GainHF;
        _listenerReverb.decayTime = eax.DecayTime;
        _listenerReverb.decayLFRatio = eax.DecayLFRatio;
        _listenerReverb.decayHFRatio = eax.DecayHFRatio;
        _listenerReverb.reflectionsDelay = eax.ReflectionsDelay;
        _listenerReverb.reflectionsGain = eax.ReflectionsGain;
        _listenerReverb.lateReverbGain = eax.LateReverbGain;
        _listenerReverb.lateReverbDelay = eax.LateReverbDelay;
        _listenerReverb.echoTime = eax.EchoTime;
        _listenerReverb.echoDepth = eax.EchoDepth;
        _listenerReverb.modulationTime = eax.ModulationTime;
        _listenerReverb.modulationDepth = eax.ModulationDepth;
        _listenerReverb.airAbsorptionGainHF = eax.AirAbsorptionGainHF;
        _listenerReverb.hfReference = eax.HFReference;
        _listenerReverb.lfReference = eax.LFReference;
        _listenerReverb.roomRolloffFactor = eax.RoomRolloffFactor;
        _listenerReverb.decayHFLimit = eax.DecayHFLimit;
        _listenerReverb.dirty = true;
        _listenerReverb.Update();
    }

    public uint GetOrCreateStreamBuffer(AudioStream stream)
    {
        if (!IsAvailable)
            return 0;

        ulong id = stream.GetInstanceId();
        if (_streamBuffers.TryGetValue(id, out uint cached))
            return cached;

        var playback = stream.InstantiatePlayback();
        if (playback == null)
            return 0;

        double mixRate = AudioServer.GetMixRate();
        if (mixRate <= 0)
            mixRate = 48000.0;

        double lengthSec = stream.GetLength();
        long maxFrames = lengthSec > 0.0
            ? (long)(lengthSec * mixRate) + MixChunkFrames
            : (long)mixRate * 60;

        var pcm = new List<short>((int)Math.Min(maxFrames, (long)mixRate * 10) * 2);
        playback.Start();
        long pulled = 0;
        while (pulled < maxFrames)
        {
            Vector2[] chunk = playback.MixAudio(1.0f, MixChunkFrames);
            if (chunk == null || chunk.Length == 0)
                break;

            for (int i = 0; i < chunk.Length; i++)
            {
                pcm.Add(FloatToPcm16(chunk[i].X));
                pcm.Add(FloatToPcm16(chunk[i].Y));
            }

            pulled += chunk.Length;
            if (chunk.Length < MixChunkFrames)
                break;
        }
        playback.Stop();

        if (pcm.Count == 0)
            return 0;

        _context!.MakeCurrent();
        uint buffer = AL.GenBuffer();
        if (buffer == 0)
            return 0;

        short[] data = pcm.ToArray();
        int format = AL.GetSoundFormat(2, 16);
        fixed (short* ptr = data)
        {
            AL.BufferData(buffer, format, (nint)ptr, data.Length * sizeof(short), (int)mixRate);
        }

        _streamBuffers[id] = buffer;
        _ownedBuffers.Add(buffer);
        return buffer;
    }

    public uint CreatePcmBuffer(ReadOnlySpan<short> pcm16Mono, int sampleRate)
    {
        if (!IsAvailable || pcm16Mono.IsEmpty || sampleRate <= 0)
            return 0;

        _context!.MakeCurrent();
        uint buffer = AL.GenBuffer();
        if (buffer == 0)
            return 0;

        int format = AL.GetSoundFormat(1, 16);
        fixed (short* ptr = pcm16Mono)
        {
            AL.BufferData(buffer, format, (nint)ptr, pcm16Mono.Length * sizeof(short), sampleRate);
        }

        _ownedBuffers.Add(buffer);
        return buffer;
    }

    public ActiveAlSource? SpawnOneShot(
        uint bufferHandle,
        Vector3 position,
        float gainLinear,
        float pitchScale,
        float referenceDistance,
        float maxDistance,
        float initialGainLf,
        float initialGainHf)
    {
        if (!IsAvailable || bufferHandle == 0)
            return null;

        _context!.MakeCurrent();
        uint sourceId = AL.GenSource();
        if (sourceId == 0)
            return null;

        var source = new OpenAL.managed.ALSource(sourceId);
        source.SetBuffer(bufferHandle);
        source.SetRelative(false);
        source.SetSpatialise(true);
        source.SetLooping(false);
        source.SetGain(MathF.Max(0f, gainLinear));
        source.SetPitch(Math.Clamp(pitchScale, 0.01f, 8f));
        source.SetReferenceDistance(MathF.Max(0.05f, referenceDistance));
        source.SetMaxDistance(MathF.Max(0.1f, maxDistance));
        source.SetRolloff(1f);
        source.SetPosition([position.X, position.Y, position.Z]);

        var filter = new ALFilter(initialGainLf, initialGainHf);
        source.SetFilter(_listenerReverb, filter, _fullFilter);
        source.Play();

        return new ActiveAlSource(source, filter);
    }

    public ActiveAlSource? CreatePersistentSource(
        uint bufferHandle,
        Vector3 position,
        bool looping,
        float gainLinear,
        float pitchScale,
        float referenceDistance,
        float maxDistance)
    {
        if (!IsAvailable)
            return null;

        _context!.MakeCurrent();
        uint sourceId = AL.GenSource();
        if (sourceId == 0)
            return null;

        var source = new OpenAL.managed.ALSource(sourceId);
        if (bufferHandle != 0)
            source.SetBuffer(bufferHandle);
        source.SetRelative(false);
        source.SetSpatialise(true);
        source.SetLooping(looping);
        source.SetGain(MathF.Max(0f, gainLinear));
        source.SetPitch(Math.Clamp(pitchScale, 0.01f, 8f));
        source.SetReferenceDistance(MathF.Max(0.05f, referenceDistance));
        source.SetMaxDistance(MathF.Max(0.1f, maxDistance));
        source.SetRolloff(1f);
        source.SetPosition([position.X, position.Y, position.Z]);

        var filter = new ALFilter(1f, 1f);
        source.SetFilter(_listenerReverb, filter, _fullFilter);
        return new ActiveAlSource(source, filter) { HasBuffer = bufferHandle != 0 };
    }

    public void UpdateSourceTransformAndParams(
        ActiveAlSource active,
        Vector3 position,
        float gainLinear,
        float pitchScale,
        float maxDistance)
    {
        if (!IsAvailable || active.Disposed)
            return;

        _context!.MakeCurrent();
        active.Source.SetPosition([position.X, position.Y, position.Z]);
        active.Source.SetGain(MathF.Max(0f, gainLinear));
        active.Source.SetPitch(Math.Clamp(pitchScale, 0.01f, 8f));
        active.Source.SetMaxDistance(MathF.Max(0.1f, maxDistance));
    }

    public void SetSourceBuffer(ActiveAlSource active, uint bufferHandle, bool looping)
    {
        if (!IsAvailable || active.Disposed)
            return;

        _context!.MakeCurrent();
        active.Source.Stop();
        AL.Sourcei(active.Source.ID, AL.AL_BUFFER, (int)bufferHandle);
        active.Source.SetLooping(looping);
        active.HasBuffer = bufferHandle != 0;
    }

    public void PlaySource(ActiveAlSource active)
    {
        if (!IsAvailable || active.Disposed || !active.HasBuffer)
            return;

        _context!.MakeCurrent();
        active.Source.Play();
    }

    public void StopSource(ActiveAlSource active)
    {
        if (!IsAvailable || active.Disposed)
            return;

        _context!.MakeCurrent();
        active.Source.Stop();
    }

    public bool IsSourcePlaying(ActiveAlSource active)
    {
        if (!IsAvailable || active.Disposed)
            return false;

        int state = AL.GetSourcei(active.Source.ID, AL.AL_SOURCE_STATE);
        return state == AL.AL_PLAYING;
    }

    public void UpdateSourceFilter(ActiveAlSource active, float gainLf, float gainHf)
    {
        if (!IsAvailable || active.Disposed)
            return;

        active.Filter.SetGain(gainLf, gainHf);
        active.Source.SetFilter(_listenerReverb, active.Filter, _fullFilter);
    }

    public bool IsSourceFinished(ActiveAlSource active)
    {
        if (!IsAvailable || active.Disposed)
            return true;

        int state = AL.GetSourcei(active.Source.ID, AL.AL_SOURCE_STATE);
        return state == AL.AL_STOPPED;
    }

    public void ProcessContext()
    {
        if (!IsAvailable)
            return;

        _context!.Process();
    }

    private static short FloatToPcm16(float sample)
    {
        float clamped = Math.Clamp(sample, -1.0f, 1.0f);
        return (short)(clamped * short.MaxValue);
    }

    public void Dispose()
    {
        if (_context != null)
        {
            try
            {
                _context.MakeCurrent();
                foreach (uint buf in _ownedBuffers)
                {
                    if (buf != 0)
                        AL.DeleteBuffer(buf);
                }
            }
            catch
            {
            }
        }

        _ownedBuffers.Clear();
        _streamBuffers.Clear();

        _listenerReverb = null;
        _fullFilter = null;

        if (_context != null)
        {
            try
            {
                AL.MakeContextCurrent(IntPtr.Zero);
                _context.Destroy();
            }
            catch
            {
            }
            _context = null;
        }

        if (_device != null)
        {
            try
            {
                _device.Close();
            }
            catch
            {
            }
            _device = null;
        }
    }

    internal sealed class ActiveAlSource : IDisposable
    {
        public OpenAL.managed.ALSource Source { get; }
        public ALFilter Filter { get; }
        public bool HasBuffer { get; set; }
        public bool Disposed { get; private set; }

        public ActiveAlSource(OpenAL.managed.ALSource source, ALFilter filter)
        {
            Source = source;
            Filter = filter;
        }

        public void Dispose()
        {
            if (Disposed)
                return;

            Disposed = true;
            try
            {
                Source.Stop();
                Source.Dispose();
            }
            catch
            {
            }
        }
    }
}
