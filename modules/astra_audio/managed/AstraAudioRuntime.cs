using System;

namespace Astra.Audio;

/// <summary>
/// Process-wide singleton facade for <see cref="AstraAudioEngine"/>.
/// Set environment variable <c>ASTRA_DISABLE_VERCIDIUM_AUDIO=1</c> to force fallback to Godot audio.
/// </summary>
public static class AstraAudioRuntime
{
    public const string DisableEnvVar = "ASTRA_DISABLE_VERCIDIUM_AUDIO";

    private static readonly object Sync = new();
    private static AstraAudioEngine? _engine;

    public static bool IsDisabledByEnvironment =>
        string.Equals(Environment.GetEnvironmentVariable(DisableEnvVar), "1", StringComparison.OrdinalIgnoreCase);

    public static AstraAudioEngine? Engine
    {
        get
        {
            lock (Sync)
            {
                return _engine;
            }
        }
    }

    public static bool IsAvailable => !IsDisabledByEnvironment && Engine?.IsInitialized == true;
    public static bool IsPlaybackAvailable => IsAvailable && Engine?.IsPlaybackActive == true;

    public static AstraAudioEngine? EnsureInitialized(AstraAudioWorldConfig? config = null)
    {
        if (IsDisabledByEnvironment)
            return null;

        lock (Sync)
        {
            if (_engine != null && _engine.IsInitialized)
                return _engine;

            _engine?.Dispose();
            _engine = new AstraAudioEngine();
            _engine.Initialize(config);
            return _engine;
        }
    }

    public static void Shutdown()
    {
        lock (Sync)
        {
            _engine?.Dispose();
            _engine = null;
        }
    }
}
