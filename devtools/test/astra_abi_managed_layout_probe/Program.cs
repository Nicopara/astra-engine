using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.Json;

if (args.Length != 1)
{
    Console.Error.WriteLine("Usage: ManagedLayoutAudit <engine-root>");
    return 2;
}

var root = Path.GetFullPath(args[0]);
var options = new JsonSerializerOptions { PropertyNameCaseInsensitive = true };
var mirrors = JsonSerializer.Deserialize<List<Mirror>>(
    File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "astra_abi_managed_mirrors.json")), options)
    ?? throw new InvalidOperationException("Managed mirror manifest is empty.");
var assemblies = new Dictionary<string, Assembly>(StringComparer.OrdinalIgnoreCase);
var failures = 0;

foreach (var mirror in mirrors)
{
    try
    {
        if (!assemblies.TryGetValue(mirror.Assembly, out var assembly))
        {
            assembly = AppDomain.CurrentDomain.GetAssemblies().FirstOrDefault(candidate =>
                string.Equals(candidate.GetName().Name, mirror.Assembly, StringComparison.OrdinalIgnoreCase));
            if (assembly is null)
            {
                var path = FindAssembly(root, mirror.Assembly);
                assembly = Assembly.LoadFrom(path);
            }
            assemblies.Add(mirror.Assembly, assembly);
        }

        var matches = assembly.GetTypes().Where(type =>
            type.IsValueType && !type.IsEnum && type.Name == mirror.Managed).ToArray();
        if (matches.Length != 1)
        {
            Console.WriteLine($"FAIL|{mirror.Native}|{mirror.Managed}|type_count={matches.Length}");
            failures++;
            continue;
        }

        var type = matches[0];
        var layout = type.StructLayoutAttribute?.Value.ToString() ?? "Auto";
        var actual = Marshal.SizeOf(type);
        if (actual != mirror.Size || layout != "Sequential")
        {
            Console.WriteLine(
                $"FAIL|{mirror.Native}|{mirror.Managed}|expected={mirror.Size}|actual={actual}|layout={layout}");
            failures++;
        }
    }
    catch (Exception error)
    {
        Console.WriteLine($"FAIL|{mirror.Native}|{mirror.Managed}|{error.GetType().Name}: {error.Message}");
        failures++;
    }
}

Console.WriteLine($"ABI_MANAGED_LAYOUT|total={mirrors.Count}|failures={failures}");
return failures == 0 ? 0 : 1;

static string FindAssembly(string root, string name)
{
    var modules = Path.Combine(root, "modules");
    var candidates = Directory.EnumerateFiles(modules, name + ".dll", SearchOption.AllDirectories)
        .Where(path => !path.Contains($"{Path.DirectorySeparatorChar}obj{Path.DirectorySeparatorChar}"))
        .ToArray();
    if (candidates.Length == 0)
        throw new FileNotFoundException($"Assembly {name}.dll was not found under {modules}.");

    return candidates
        .OrderByDescending(path => path.Contains($"{Path.DirectorySeparatorChar}Release{Path.DirectorySeparatorChar}"))
        .ThenByDescending(File.GetLastWriteTimeUtc)
        .First();
}

internal sealed class Mirror
{
    public string Native { get; set; } = "";
    public string Managed { get; set; } = "";
    public string Assembly { get; set; } = "";
    public int Size { get; set; }
}
