using System;

namespace Astra.Mcp;

/// <summary>
/// Process-wide singleton lifecycle facade for <see cref="AstraMcpServer"/>,
/// mirroring <c>Astra.Audio.AstraAudioRuntime</c>.
/// Set <c>ASTRA_DISABLE_MCP=1</c> to disable the runtime MCP server.
/// </summary>
public static class AstraMcpRuntime
{
    public const string DisableEnvVar = "ASTRA_DISABLE_MCP";

    private static readonly object Sync = new();
    private static AstraMcpServer _server;

    public static event Action<AstraMcpServer> OnServerCreated;

    public static bool IsDisabledByEnvironment =>
        string.Equals(Environment.GetEnvironmentVariable(DisableEnvVar), "1", StringComparison.OrdinalIgnoreCase);

    public static AstraMcpServer Server
    {
        get { lock (Sync) return _server; }
    }

    public static bool IsAvailable => !IsDisabledByEnvironment && Server?.IsRunning == true;

    public static AstraMcpServer EnsureInitialized(AstraMcpConfig config = null)
    {
        if (IsDisabledByEnvironment)
            return null;

        lock (Sync)
        {
            if (_server != null && _server.IsRunning)
                return _server;

            _server ??= new AstraMcpServer();
            OnServerCreated?.Invoke(_server);
            if (!_server.Start(config ?? new AstraMcpConfig(), out string error))
                throw new InvalidOperationException("Failed to start Astra.Mcp server: " + error);
            return _server;
        }
    }

    public static AstraMcpServer EnsureCreated()
    {
        lock (Sync)
        {
            if (_server == null)
            {
                _server = new AstraMcpServer();
                OnServerCreated?.Invoke(_server);
            }
            return _server;
        }
    }

    public static void Shutdown()
    {
        lock (Sync)
        {
            _server?.Dispose();
            _server = null;
        }
    }
}
