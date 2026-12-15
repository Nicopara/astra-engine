using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.CompilerServices;
using System.Text.Json.Nodes;
using Astra.Mcp;

namespace Astra.VfxSandbox
{
    public static class AstraVfxSandboxMcp
    {
        private static bool _hooked;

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
            foreach (var r in required) req.Add(r);
            return new JsonObject { ["type"] = "object", ["properties"] = props, ["required"] = req, ["additionalProperties"] = false };
        }

        public static void Register(AstraMcpToolRegistry registry)
        {
            if (registry == null) return;

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_get_telemetry",
                "Read Astra.VfxSandbox live RenderingDevice telemetry, compiled bundle count, VRAM bytes, and last compile/bake timings.",
                Schema(new JsonObject()),
                _ => AstraMcpToolResult.Complete(BuildTelemetryJson()),
                category: "vfx_sandbox",
                tags: new[] { "vfx", "sandbox", "telemetry", "gpu" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_reload_bundle",
                "Hot-reload an .astravfx.json shader/parameter bundle live in the viewport.",
                Schema(new JsonObject
                {
                    ["path"] = new JsonObject { ["type"] = "string" },
                }, "path"),
                args =>
                {
                    string path = args?["path"]?.GetValue<string>() ?? "";
                    var cfg = VfxSandboxBakeConfig.Default;
                    cfg.Flags = 1u;
                    bool ok = AstraVfxSandbox.BakeFlipbook(path, path, cfg);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = ok, ["path"] = path });
                },
                category: "vfx_sandbox",
                tags: new[] { "vfx", "hot-reload", "shader" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_bake_flipbook",
                "Bake an .astravfx.json bundle into a flipbook texture atlas (PNG/EXR/WebP) and sibling .gdshader via headless RenderingDevice.",
                Schema(new JsonObject
                {
                    ["bundlePath"] = new JsonObject { ["type"] = "string" },
                    ["outputPath"] = new JsonObject { ["type"] = "string" },
                    ["width"] = new JsonObject { ["type"] = "integer", ["minimum"] = 16 },
                    ["height"] = new JsonObject { ["type"] = "integer", ["minimum"] = 16 },
                    ["frameCount"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["cols"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["rows"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["format"] = new JsonObject { ["type"] = "string" },
                    ["fps"] = new JsonObject { ["type"] = "number", ["minimum"] = 1.0 },
                }, "bundlePath", "outputPath"),
                args =>
                {
                    string bundlePath = args?["bundlePath"]?.GetValue<string>() ?? "";
                    string outputPath = args?["outputPath"]?.GetValue<string>() ?? "";
                    var cfg = VfxSandboxBakeConfig.Default;
                    if (args?["width"] != null) cfg.Width = (uint)Math.Max(16, args["width"]!.GetValue<int>());
                    if (args?["height"] != null) cfg.Height = (uint)Math.Max(16, args["height"]!.GetValue<int>());
                    if (args?["frameCount"] != null) cfg.FrameCount = (uint)Math.Max(1, args["frameCount"]!.GetValue<int>());
                    if (args?["cols"] != null) cfg.Cols = (uint)Math.Max(1, args["cols"]!.GetValue<int>());
                    if (args?["rows"] != null) cfg.Rows = (uint)Math.Max(1, args["rows"]!.GetValue<int>());
                    if (args?["fps"] != null) cfg.Fps = Math.Max(1.0f, args["fps"]!.GetValue<float>());
                    string fmt = (args?["format"]?.GetValue<string>() ?? "png").ToLowerInvariant();
                    cfg.FormatEnum = fmt == "exr" ? 1u : (fmt == "webp" ? 2u : 0u);
                    bool ok = AstraVfxSandbox.BakeFlipbook(bundlePath, outputPath, cfg);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = ok, ["bundlePath"] = bundlePath, ["outputPath"] = outputPath });
                },
                category: "vfx_sandbox",
                tags: new[] { "vfx", "bake", "flipbook" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_run_cpp",
                "Compile and execute an out-of-process headless C++20 sandbox directory against astra_vfx_sdk.h and return diagnostics.",
                Schema(new JsonObject
                {
                    ["sourceDir"] = new JsonObject { ["type"] = "string" },
                    ["outputDir"] = new JsonObject { ["type"] = "string" },
                    ["width"] = new JsonObject { ["type"] = "integer", ["minimum"] = 16 },
                    ["height"] = new JsonObject { ["type"] = "integer", ["minimum"] = 16 },
                    ["frameCount"] = new JsonObject { ["type"] = "integer", ["minimum"] = 1 },
                    ["fps"] = new JsonObject { ["type"] = "number", ["minimum"] = 1.0 },
                }, "sourceDir", "outputDir"),
                args =>
                {
                    string srcDir = args?["sourceDir"]?.GetValue<string>() ?? "";
                    string outDir = args?["outputDir"]?.GetValue<string>() ?? "";
                    var cfg = VfxSandboxBakeConfig.Default;
                    if (args?["width"] != null) cfg.Width = (uint)Math.Max(16, args["width"]!.GetValue<int>());
                    if (args?["height"] != null) cfg.Height = (uint)Math.Max(16, args["height"]!.GetValue<int>());
                    if (args?["frameCount"] != null) cfg.FrameCount = (uint)Math.Max(1, args["frameCount"]!.GetValue<int>());
                    if (args?["fps"] != null) cfg.Fps = Math.Max(1.0f, args["fps"]!.GetValue<float>());
                    bool ok = AstraVfxSandbox.RunCppSandbox(srcDir, outDir, out string diag, cfg);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = ok, ["sourceDir"] = srcDir, ["outputDir"] = outDir, ["diagnostics"] = diag });
                },
                category: "vfx_sandbox",
                tags: new[] { "vfx", "cpp", "sandbox", "headless" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_list_bundles",
                "Discover .astravfx.json bundles under a search directory.",
                Schema(new JsonObject
                {
                    ["searchDir"] = new JsonObject { ["type"] = "string" },
                }),
                args =>
                {
                    string dir = args?["searchDir"]?.GetValue<string>() ?? ".";
                    var items = new JsonArray();
                    if (Directory.Exists(dir))
                    {
                        foreach (string f in Directory.EnumerateFiles(dir, "*.astravfx.json", SearchOption.AllDirectories))
                        {
                            items.Add(f);
                        }
                    }
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = true, ["bundles"] = items });
                },
                category: "vfx_sandbox",
                tags: new[] { "vfx", "bundles" }
            ));

            registry.RegisterTool(new AstraMcpToolDefinition(
                "vfx_sandbox_bake_spirv",
                "Trigger SPIR-V precompilation / reload check on an .astravfx.json bundle for mobile/release readiness.",
                Schema(new JsonObject
                {
                    ["path"] = new JsonObject { ["type"] = "string" },
                }, "path"),
                args =>
                {
                    string path = args?["path"]?.GetValue<string>() ?? "";
                    var cfg = VfxSandboxBakeConfig.Default;
                    cfg.Flags = 1u;
                    bool ok = AstraVfxSandbox.BakeFlipbook(path, path, cfg);
                    return AstraMcpToolResult.Complete(new JsonObject { ["ok"] = ok, ["path"] = path });
                },
                category: "vfx_sandbox",
                tags: new[] { "vfx", "spirv", "mobile" }
            ));

            registry.RegisterResource(new AstraMcpResourceDefinition(
                "astra://vfx_sandbox/telemetry",
                "Astra VFX Sandbox Telemetry",
                "Live GPU instance count, compiled bundles, hot-reloads, bakes, and VRAM usage.",
                "application/json",
                () => BuildTelemetryJson().ToJsonString(),
                threadSafe: true,
                cacheTtlMs: 100
            ));
        }

        private static JsonObject BuildTelemetryJson()
        {
            VfxSandboxTelemetry t = AstraVfxSandbox.GetTelemetry();
            return new JsonObject
            {
                ["using_native_abi"] = AstraVfxSandbox.UsingNativeAbi,
                ["active_instances"] = (int)t.ActiveInstances,
                ["compiled_bundles"] = (int)t.CompiledBundles,
                ["fallback_instances"] = (int)t.FallbackInstances,
                ["reload_count"] = (int)t.ReloadCount,
                ["bake_count"] = (int)t.BakeCount,
                ["last_error_code"] = (int)t.LastErrorCode,
                ["gpu_dispatch_count"] = (int)t.GpuDispatchCount,
                ["render_cpu_us"] = t.RenderCpuUs,
                ["last_bake_ms"] = t.LastBakeMs,
                ["last_compile_ms"] = t.LastCompileMs,
                ["vram_bytes"] = (long)t.VramBytes,
            };
        }
    }
}
