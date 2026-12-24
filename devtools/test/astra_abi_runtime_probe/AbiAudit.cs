using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using Godot;

public partial class AbiAudit : Node
{
    private static readonly Dictionary<string, uint> ExpectedVersions = new()
    {
        ["astra_ai"] = 1,
        ["astra_animation"] = 4,
        ["astra_atmosphere"] = 1,
        ["astra_dsp"] = 1,
        ["astra_feel"] = 1,
        ["astra_fire"] = 1,
        ["astra_horde_nav"] = 1,
        ["astra_lod"] = 1,
        ["astra_mcp"] = 1,
        ["astra_net"] = 1,
        ["astra_particles"] = 1,
        ["astra_pcg"] = 1,
        ["astra_physx_abi"] = 2,
        ["astra_ui"] = 2,
        ["astra_vfx_sandbox"] = 1,
        ["astra_voxel"] = 4,
        ["astra_world"] = 2,
    };

    public override unsafe void _Ready()
    {
        Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;
        var assembly = typeof(AbiAudit).Assembly;
        string resourceName = assembly.GetManifestResourceNames()
            .Single(name => name.EndsWith("expected_exports.txt", StringComparison.Ordinal));
        using Stream resourceStream = assembly.GetManifestResourceStream(resourceName)
            ?? throw new InvalidOperationException($"Missing embedded resource: {resourceName}");
        using var reader = new StreamReader(resourceStream);
        string[] rows = reader.ReadToEnd()
            .Split('\n', StringSplitOptions.RemoveEmptyEntries)
            .Select(line => line.Trim('\r'))
            .ToArray();
        nint executable = NativeLibrary.GetMainProgramHandle();
        bool requirePhysx = System.Environment.GetEnvironmentVariable("ASTRA_ABI_REQUIRE_PHYSX") == "1";
        var report = new StringBuilder();
        int totalExpected = 0;
        int totalFound = 0;
        int failures = 0;

        foreach (var group in rows.Select(line => line.Split('|')).GroupBy(parts => parts[0]).OrderBy(g => g.Key))
        {
            var missing = new List<string>();
            int found = 0;
            foreach (string[] parts in group)
            {
                if (NativeLibrary.TryGetExport(executable, parts[1], out _))
                {
                    found++;
                }
                else
                {
                    missing.Add(parts[1]);
                }
            }

            totalExpected += group.Count();
            totalFound += found;
            failures += missing.Count;

            // A module can hold a second ABI, such as the active ragdoll in astra_animation; report the module's own.
            string[] versions = group.Select(part => part[1]).Where(name => name.EndsWith("_abi_version")).ToArray();
            string versionName = versions.Length == 1 ? versions[0] : versions.Single(name => name == group.Key + "_abi_version");
            string version = "unavailable";
            uint actualVersion = 0;
            if (NativeLibrary.TryGetExport(executable, versionName, out nint versionAddress))
            {
                actualVersion = ((delegate* unmanaged[Cdecl]<uint>)versionAddress)();
                version = actualVersion.ToString();
            }

            uint expectedVersion = ExpectedVersions[group.Key];
            bool physxInactive = group.Key == "astra_physx_abi" && actualVersion == 0 && !requirePhysx;
            if (actualVersion != expectedVersion && !physxInactive)
            {
                failures++;
                GD.Print($"  VERSION_MISMATCH: {group.Key} expected={expectedVersion} actual={version}");
            }

            GD.Print($"ABI_RUNTIME_AUDIT|{group.Key}|{found}/{group.Count()}|version={version}");
            report.AppendLine($"{group.Key}|{found}/{group.Count()}|version={version}");
            foreach (string name in missing)
            {
                GD.Print($"  MISSING: {name}");
                report.AppendLine($"  MISSING: {name}");
            }
        }

        GD.Print($"ABI_RUNTIME_AUDIT|TOTAL|{totalFound}/{totalExpected}|failures={failures}");
        report.Insert(0, $"TOTAL|{totalFound}/{totalExpected}|failures={failures}{System.Environment.NewLine}");
        string? reportPath = System.Environment.GetEnvironmentVariable("ASTRA_ABI_REPORT");
        if (!string.IsNullOrEmpty(reportPath))
        {
            File.WriteAllText(reportPath, report.ToString());
        }

        GetTree().Quit(failures == 0 ? 0 : 1);
    }
}
