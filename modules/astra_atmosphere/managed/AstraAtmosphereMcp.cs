#nullable enable
using System;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.Atmosphere;

public interface IAstraAtmosphereTelemetrySource
{
    JsonObject GetTelemetryJson();
    bool TrySetPlanetPreset(string presetName, Vector3? center, float? radiusM, int? qualityTier);
}

public static class AstraAtmosphereMcp
{
    private static bool _hooked;
    public static IAstraAtmosphereTelemetrySource? TelemetrySource { get; set; }

    [ModuleInitializer]
    internal static void AutoHook()
    {
        if (_hooked) return;
        _hooked = true;
        AstraMcpRuntime.OnServerCreated += srv => { if (srv?.Registry != null) Register(srv.Registry); };
        if (AstraMcpRuntime.Server?.Registry != null) Register(AstraMcpRuntime.Server.Registry);
    }

    private static JsonObject Schema(JsonObject props, params string[] required)
    {
        var req = new JsonArray();
        foreach (string r in required) req.Add(r);
        return new JsonObject
        {
            ["type"] = "object",
            ["properties"] = props,
            ["required"] = req,
            ["additionalProperties"] = false,
        };
    }

    public static void Register(AstraMcpToolRegistry registry)
    {
        if (registry == null) return;

        registry.RegisterTool(new AstraMcpToolDefinition(
            "atmo_get_telemetry",
            "Read 3D spherical atmosphere telemetry: active planet preset, radius, camera altitude, quality tier, ISA density/pressure/temperature, and active planet count.",
            Schema(new JsonObject()),
            _ =>
            {
                if (TelemetrySource != null)
                {
                    return AstraMcpToolResult.Complete(TelemetrySource.GetTelemetryJson());
                }

                AstraAtmosphereSystem.TryGetFirstPlanet(out long id, out AstraPlanetAtmoDesc desc);
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["active"] = id > 0,
                    ["nativeAbiAvailable"] = AstraAtmosphereSystem.IsNativeAvailable,
                    ["planetCount"] = AstraAtmosphereSystem.PlanetCount,
                    ["preset"] = ((AstraPlanetAtmoPreset)desc.Preset).ToString(),
                    ["radiusM"] = desc.RadiusM,
                    ["atmoThicknessM"] = desc.AtmoThicknessM,
                });
            },
            category: "atmosphere",
            tags: new[] { "atmosphere", "planet", "isa", "telemetry", "aero" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "atmo_sample_point",
            "Sample 3D spherical atmospheric ISA state (altitude, up normal, pressure, density, temperature, speed of sound, wind) and optional aerodynamic drag/Mach/re-entry heat flux at a world coordinate.",
            Schema(new JsonObject
            {
                ["x"] = new JsonObject { ["type"] = "number" },
                ["y"] = new JsonObject { ["type"] = "number" },
                ["z"] = new JsonObject { ["type"] = "number" },
                ["vx"] = new JsonObject { ["type"] = "number" },
                ["vy"] = new JsonObject { ["type"] = "number" },
                ["vz"] = new JsonObject { ["type"] = "number" },
                ["dragCoeff"] = new JsonObject { ["type"] = "number" },
                ["areaM2"] = new JsonObject { ["type"] = "number" },
                ["noseRadiusM"] = new JsonObject { ["type"] = "number" },
            }, "x", "y", "z"),
            args =>
            {
                float x = args?["x"]?.GetValue<float>() ?? 0f;
                float y = args?["y"]?.GetValue<float>() ?? 0f;
                float z = args?["z"]?.GetValue<float>() ?? 0f;
                bool ok = AstraAtmosphereSystem.Sample(new Vector3(x, y, z), out AstraAtmoSample s);
                if (!ok)
                {
                    return AstraMcpToolResult.Complete(new JsonObject
                    {
                        ["ok"] = false,
                        ["error"] = "No planet atmosphere registered.",
                    });
                }

                var res = new JsonObject
                {
                    ["ok"] = true,
                    ["planetId"] = s.PlanetId,
                    ["altitudeM"] = s.AltitudeM,
                    ["up"] = new JsonArray { s.UpX, s.UpY, s.UpZ },
                    ["pressurePa"] = s.PressurePa,
                    ["densityKgM3"] = s.DensityKgM3,
                    ["temperatureK"] = s.TemperatureK,
                    ["speedOfSoundMps"] = s.SpeedOfSoundMps,
                    ["wind"] = new JsonArray { s.WindX, s.WindY, s.WindZ },
                    ["rayleighDensity"] = s.RayleighDensity,
                    ["mieDensity"] = s.MieDensity,
                    ["ozoneDensity"] = s.OzoneDensity,
                };

                if (args?["vx"] != null || args?["vy"] != null || args?["vz"] != null)
                {
                    var inp = new AstraAeroInput
                    {
                        PosX = x,
                        PosY = y,
                        PosZ = z,
                        VelX = args?["vx"]?.GetValue<float>() ?? 0f,
                        VelY = args?["vy"]?.GetValue<float>() ?? 0f,
                        VelZ = args?["vz"]?.GetValue<float>() ?? 0f,
                        DragCoeff = args?["dragCoeff"]?.GetValue<float>() ?? 0.47f,
                        AreaM2 = args?["areaM2"]?.GetValue<float>() ?? 1.0f,
                        NoseRadiusM = args?["noseRadiusM"]?.GetValue<float>() ?? 0.5f,
                    };
                    Span<AstraAeroInput> inSpan = stackalloc AstraAeroInput[1] { inp };
                    Span<AstraAeroOutput> outSpan = stackalloc AstraAeroOutput[1];
                    AstraAtmosphereSystem.ComputeAero(inSpan, outSpan);
                    ref readonly var ao = ref outSpan[0];
                    res["aero"] = new JsonObject
                    {
                        ["drag"] = new JsonArray { ao.DragX, ao.DragY, ao.DragZ },
                        ["machNumber"] = ao.MachNumber,
                        ["dynamicPressurePa"] = ao.DynamicPressurePa,
                        ["heatFluxWM2"] = ao.HeatFluxWM2,
                        ["plasmaIntensity01"] = ao.PlasmaIntensity01,
                    };
                }

                return AstraMcpToolResult.Complete(res);
            },
            category: "atmosphere",
            tags: new[] { "atmosphere", "sample", "isa", "aero", "reentry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "atmo_set_planet",
            "Configure the active 3D spherical planet atmosphere preset (Earth, Mars, Titan, Moon), center, radius, and Hillaire shader quality tier (0=Low, 1=Medium, 2=High, 3=Epic).",
            Schema(new JsonObject
            {
                ["preset"] = new JsonObject { ["type"] = "string", ["enum"] = new JsonArray { "Earth", "Mars", "Titan", "Moon" } },
                ["centerX"] = new JsonObject { ["type"] = "number" },
                ["centerY"] = new JsonObject { ["type"] = "number" },
                ["centerZ"] = new JsonObject { ["type"] = "number" },
                ["radiusM"] = new JsonObject { ["type"] = "number", ["minimum"] = 100.0 },
                ["qualityTier"] = new JsonObject { ["type"] = "integer", ["minimum"] = 0, ["maximum"] = 3 },
            }, "preset"),
            args =>
            {
                string presetName = args?["preset"]?.GetValue<string>() ?? "Earth";
                Vector3? center = null;
                if (args?["centerX"] != null || args?["centerY"] != null || args?["centerZ"] != null)
                {
                    center = new Vector3(
                        args?["centerX"]?.GetValue<float>() ?? 0f,
                        args?["centerY"]?.GetValue<float>() ?? 0f,
                        args?["centerZ"]?.GetValue<float>() ?? 0f
                    );
                }
                float? radiusM = args?["radiusM"]?.GetValue<float>();
                int? qualityTier = args?["qualityTier"]?.GetValue<int>();

                bool applied = TelemetrySource?.TrySetPlanetPreset(presetName, center, radiusM, qualityTier) ?? false;
                return AstraMcpToolResult.Complete(new JsonObject
                {
                    ["ok"] = true,
                    ["appliedToScene"] = applied,
                    ["preset"] = presetName,
                    ["qualityTier"] = qualityTier,
                });
            },
            category: "atmosphere",
            tags: new[] { "atmosphere", "planet", "preset", "quality" }
        ));
    }
}
