using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;

namespace Astra.Mcp;

public sealed class AstraMcpToolDefinition
{
    public string Name;
    public string Category;
    public string Description;
    public string[] Tags;
    public JsonObject InputSchema;
    public JsonObject OutputSchema;
    public bool IsAsyncTask;
    public bool RequiresApproval;
    public bool ThreadSafe;
    public Func<JsonObject, JsonNode> Handler;
    public Func<JsonObject, AstraMcpToolResult> RichHandler;

    public AstraMcpToolDefinition(
        string name,
        string description,
        JsonObject inputSchema,
        Func<JsonObject, JsonNode> handler,
        string category = "core",
        string[] tags = null,
        JsonObject outputSchema = null,
        bool isAsyncTask = false,
        bool requiresApproval = false,
        bool threadSafe = false)
    {
        Name = name;
        Category = string.IsNullOrEmpty(category) ? "core" : category;
        Description = description ?? "";
        Tags = tags ?? Array.Empty<string>();
        InputSchema = inputSchema ?? CreateEmptyObjectSchema();
        OutputSchema = outputSchema;
        IsAsyncTask = isAsyncTask;
        RequiresApproval = requiresApproval;
        ThreadSafe = threadSafe;
        Handler = handler;
    }

    public AstraMcpToolDefinition(
        string name,
        string description,
        JsonObject inputSchema,
        Func<JsonObject, AstraMcpToolResult> richHandler,
        string category = "core",
        string[] tags = null,
        JsonObject outputSchema = null,
        bool isAsyncTask = false,
        bool requiresApproval = false,
        bool threadSafe = false)
    {
        Name = name;
        Category = string.IsNullOrEmpty(category) ? "core" : category;
        Description = description ?? "";
        Tags = tags ?? Array.Empty<string>();
        InputSchema = inputSchema ?? CreateEmptyObjectSchema();
        OutputSchema = outputSchema;
        IsAsyncTask = isAsyncTask;
        RequiresApproval = requiresApproval;
        ThreadSafe = threadSafe;
        RichHandler = richHandler ?? throw new ArgumentNullException(nameof(richHandler));
        Handler = args =>
        {
            AstraMcpToolResult res = RichHandler(args);
            return res?.Payload ?? new JsonObject();
        };
    }

    public static JsonObject CreateEmptyObjectSchema() => new()
    {
        ["type"] = "object",
        ["properties"] = new JsonObject(),
    };
}

public sealed class AstraMcpResourceDefinition
{
    public string Uri;
    public string Name;
    public string Description;
    public string MimeType;
    public Func<string> Reader;
    public int CacheTtlMs;
    public bool ThreadSafe;

    public AstraMcpResourceDefinition(
        string uri,
        string name,
        string description,
        string mimeType,
        Func<string> reader,
        int cacheTtlMs = 0,
        bool threadSafe = false)
    {
        Uri = uri;
        Name = name;
        Description = description ?? "";
        MimeType = string.IsNullOrEmpty(mimeType) ? "application/json" : mimeType;
        Reader = reader;
        CacheTtlMs = Math.Max(0, cacheTtlMs);
        ThreadSafe = threadSafe;
    }
}

public sealed class AstraMcpSavedSnippet
{
    public string Name;
    public string Description;
    public string[] Tags;
    public JsonArray Steps;
    public string[] ReturnVars;
}

public interface IAstraMcpToolProvider
{
    void RegisterMcpTools(AstraMcpToolRegistry registry);
}

/// <summary>
/// Thread-safe central catalog of MCP operations, Code Mode meta-tools, saved snippets/prompts,
/// and read-only resources for MCP 2.0 (2026-07-28).
/// </summary>
public sealed class AstraMcpToolRegistry
{
    /// <summary>Approval gate state shared by the router and by code mode.</summary>
    public AstraMcpApprovalLedger Approvals { get; } = new();

    private static readonly JsonSerializerOptions PrettyJson = new() { WriteIndented = true };

    private readonly ReaderWriterLockSlim _lock = new(LockRecursionPolicy.SupportsRecursion);
    private readonly Dictionary<string, AstraMcpToolDefinition> _metaTools = new(StringComparer.Ordinal);
    private readonly Dictionary<string, AstraMcpToolDefinition> _operations = new(StringComparer.Ordinal);
    private readonly Dictionary<string, AstraMcpResourceDefinition> _resources = new(StringComparer.Ordinal);
    private readonly Dictionary<string, AstraMcpSavedSnippet> _snippets = new(StringComparer.Ordinal);

    private long _catalogVersion;
    private string _snippetPersistencePath;

    public event Action<string> OnCatalogChanged;

    public long CatalogVersion => Interlocked.Read(ref _catalogVersion);

    public int MetaToolCount { get { _lock.EnterReadLock(); try { return _metaTools.Count; } finally { _lock.ExitReadLock(); } } }
    public int OperationCount { get { _lock.EnterReadLock(); try { return _operations.Count; } finally { _lock.ExitReadLock(); } } }
    public int ToolCount => OperationCount;
    public int ResourceCount { get { _lock.EnterReadLock(); try { return _resources.Count; } finally { _lock.ExitReadLock(); } } }
    public int SnippetCount { get { _lock.EnterReadLock(); try { return _snippets.Count; } finally { _lock.ExitReadLock(); } } }

    public void ConfigureSnippetPersistence(string filePath)
    {
        if (string.IsNullOrWhiteSpace(filePath)) return;
        _lock.EnterWriteLock();
        try
        {
            _snippetPersistencePath = filePath;
            LoadSnippetsUnsafe(filePath);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
    }

    public void RegisterMetaTool(AstraMcpToolDefinition tool)
    {
        if (tool == null || string.IsNullOrEmpty(tool.Name) || (tool.Handler == null && tool.RichHandler == null)) return;
        _lock.EnterWriteLock();
        try
        {
            _metaTools[tool.Name] = tool;
            Interlocked.Increment(ref _catalogVersion);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
        OnCatalogChanged?.Invoke("notifications/tools/list_changed");
    }

    public void RegisterTool(AstraMcpToolDefinition tool)
    {
        if (tool == null || string.IsNullOrEmpty(tool.Name) || (tool.Handler == null && tool.RichHandler == null)) return;
        _lock.EnterWriteLock();
        try
        {
            _operations[tool.Name] = tool;
            Interlocked.Increment(ref _catalogVersion);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
        OnCatalogChanged?.Invoke("notifications/tools/list_changed");
    }

    public bool UnregisterTool(string name)
    {
        if (string.IsNullOrEmpty(name)) return false;
        bool removed;
        _lock.EnterWriteLock();
        try
        {
            removed = _operations.Remove(name);
            if (removed) Interlocked.Increment(ref _catalogVersion);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
        if (removed) OnCatalogChanged?.Invoke("notifications/tools/list_changed");
        return removed;
    }

    public void RegisterResource(AstraMcpResourceDefinition resource)
    {
        if (resource == null || string.IsNullOrEmpty(resource.Uri) || resource.Reader == null) return;
        _lock.EnterWriteLock();
        try
        {
            _resources[resource.Uri] = resource;
            Interlocked.Increment(ref _catalogVersion);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
        OnCatalogChanged?.Invoke("notifications/resources/list_changed");
    }

    public void SaveSnippet(AstraMcpSavedSnippet snippet)
    {
        if (snippet == null || string.IsNullOrEmpty(snippet.Name) || snippet.Steps == null) return;
        _lock.EnterWriteLock();
        try
        {
            _snippets[snippet.Name] = snippet;
            Interlocked.Increment(ref _catalogVersion);
            if (!string.IsNullOrEmpty(_snippetPersistencePath))
                SaveSnippetsUnsafe(_snippetPersistencePath);
        }
        finally
        {
            _lock.ExitWriteLock();
        }
        OnCatalogChanged?.Invoke("notifications/prompts/list_changed");
    }

    public bool TryGetSnippet(string name, out AstraMcpSavedSnippet snippet)
    {
        _lock.EnterReadLock();
        try { return _snippets.TryGetValue(name ?? "", out snippet); }
        finally { _lock.ExitReadLock(); }
    }

    public bool TryGetCallable(string name, out AstraMcpToolDefinition tool)
    {
        _lock.EnterReadLock();
        try
        {
            if (_metaTools.TryGetValue(name ?? "", out tool)) return true;
            return _operations.TryGetValue(name ?? "", out tool);
        }
        finally
        {
            _lock.ExitReadLock();
        }
    }

    public bool TryGetOperation(string name, out AstraMcpToolDefinition op)
    {
        _lock.EnterReadLock();
        try { return _operations.TryGetValue(name ?? "", out op); }
        finally { _lock.ExitReadLock(); }
    }

    public bool TryGetResource(string uri, out AstraMcpResourceDefinition resource)
    {
        _lock.EnterReadLock();
        try { return _resources.TryGetValue(uri ?? "", out resource); }
        finally { _lock.ExitReadLock(); }
    }

    public JsonArray BuildToolsListJson(bool codeModeOnly, bool modernProtocol = true)
    {
        var arr = new JsonArray();
        _lock.EnterReadLock();
        try
        {
            if (codeModeOnly && _metaTools.Count > 0)
            {
                foreach (var kv in _metaTools.OrderBy(kv => kv.Key, StringComparer.Ordinal))
                    arr.Add(SerializeToolSpec(kv.Value));
                return arr;
            }

            foreach (var kv in _metaTools.OrderBy(kv => kv.Key, StringComparer.Ordinal))
                arr.Add(SerializeToolSpec(kv.Value));
            foreach (var kv in _operations.OrderBy(kv => kv.Key, StringComparer.Ordinal))
                arr.Add(SerializeToolSpec(kv.Value));
            return arr;
        }
        finally
        {
            _lock.ExitReadLock();
        }
    }

    public JsonObject SearchCatalog(string query, string categoryFilter, bool includeSchemas, int limit)
    {
        string q = (query ?? "").Trim().ToLowerInvariant();
        string cat = (categoryFilter ?? "").Trim().ToLowerInvariant();
        int maxItems = Math.Clamp(limit <= 0 ? 12 : limit, 1, 64);

        var scoredOps = new List<(int Score, AstraMcpToolDefinition Op)>();
        var categoryCounts = new SortedDictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        var snipArr = new JsonArray();
        int totalOps;

        _lock.EnterReadLock();
        try
        {
            totalOps = _operations.Count;
            foreach (var kv in _operations)
            {
                var op = kv.Value;
                categoryCounts.TryGetValue(op.Category, out int prevCount);
                categoryCounts[op.Category] = prevCount + 1;

                if (!string.IsNullOrEmpty(cat) && !string.Equals(op.Category, cat, StringComparison.OrdinalIgnoreCase))
                    continue;

                int score = ScoreMatch(q, op.Name, op.Category, op.Description, op.Tags);
                if (score > 0)
                    scoredOps.Add((score, op));
            }

            foreach (var kv in _snippets.OrderBy(kv => kv.Key, StringComparer.Ordinal))
            {
                var s = kv.Value;
                if (ScoreMatch(q, s.Name, "snippet", s.Description, s.Tags) <= 0)
                    continue;

                snipArr.Add(new JsonObject
                {
                    ["name"] = s.Name,
                    ["description"] = s.Description ?? "",
                    ["stepCount"] = s.Steps != null ? s.Steps.Count : 0,
                });
            }
        }
        finally
        {
            _lock.ExitReadLock();
        }

        scoredOps.Sort((a, b) =>
        {
            int cmp = b.Score.CompareTo(a.Score);
            return cmp != 0 ? cmp : string.Compare(a.Op.Name, b.Op.Name, StringComparison.Ordinal);
        });

        var opArr = new JsonArray();
        int take = Math.Min(maxItems, scoredOps.Count);
        for (int i = 0; i < take; i++)
        {
            var op = scoredOps[i].Op;
            var item = new JsonObject
            {
                ["name"] = op.Name,
                ["category"] = op.Category,
                ["description"] = op.Description,
                ["isAsyncTask"] = op.IsAsyncTask,
                ["requiresApproval"] = op.RequiresApproval,
                ["threadSafe"] = op.ThreadSafe,
            };
            if (op.Tags != null && op.Tags.Length > 0)
            {
                var tArr = new JsonArray();
                for (int t = 0; t < op.Tags.Length; t++) tArr.Add(op.Tags[t]);
                item["tags"] = tArr;
            }
            if (includeSchemas)
            {
                item["inputSchema"] = op.InputSchema != null ? op.InputSchema.DeepClone() : AstraMcpToolDefinition.CreateEmptyObjectSchema();
                if (op.OutputSchema != null)
                    item["outputSchema"] = op.OutputSchema.DeepClone();
            }
            opArr.Add(item);
        }

        var catObj = new JsonObject();
        foreach (var kv in categoryCounts)
            catObj[kv.Key] = kv.Value;

        return new JsonObject
        {
            ["totalRegisteredOperations"] = totalOps,
            ["matchedOperations"] = scoredOps.Count,
            ["categories"] = catObj,
            ["operations"] = opArr,
            ["snippets"] = snipArr,
        };
    }

    public JsonArray BuildResourcesListJson()
    {
        var arr = new JsonArray();
        _lock.EnterReadLock();
        try
        {
            foreach (var kv in _resources.OrderBy(kv => kv.Key, StringComparer.Ordinal))
            {
                var r = kv.Value;
                arr.Add(new JsonObject
                {
                    ["uri"] = r.Uri,
                    ["name"] = r.Name,
                    ["description"] = r.Description,
                    ["mimeType"] = r.MimeType,
                });
            }
            return arr;
        }
        finally
        {
            _lock.ExitReadLock();
        }
    }

    public JsonArray BuildPromptsListJson()
    {
        var arr = new JsonArray();
        _lock.EnterReadLock();
        try
        {
            foreach (var kv in _snippets.OrderBy(kv => kv.Key, StringComparer.Ordinal))
            {
                var s = kv.Value;
                arr.Add(new JsonObject
                {
                    ["name"] = s.Name,
                    ["description"] = string.IsNullOrEmpty(s.Description) ? "Saved Astra Code Mode workflow snippet." : s.Description,
                    ["arguments"] = new JsonArray
                    {
                        new JsonObject
                        {
                            ["name"] = "approved",
                            ["description"] = "Set to 'true' if this snippet executes mutating operations.",
                            ["required"] = false,
                        }
                    },
                });
            }
            return arr;
        }
        finally
        {
            _lock.ExitReadLock();
        }
    }

    public bool TryBuildPromptGet(string name, JsonObject arguments, out JsonObject result)
    {
        result = null;
        if (!TryGetSnippet(name, out var snip))
            return false;

        string approvedStr = arguments?["approved"]?.ToString() ?? "false";
        var executePayload = new JsonObject
        {
            ["snippetName"] = snip.Name,
            ["approved"] = string.Equals(approvedStr, "true", StringComparison.OrdinalIgnoreCase),
        };

        string promptText =
            $"Run saved Astra Code Mode snippet '{snip.Name}' ({snip.Steps?.Count ?? 0} steps) using tools/call 'arch_execute' with arguments: " +
            executePayload.ToJsonString();

        result = new JsonObject
        {
            ["description"] = snip.Description ?? "",
            ["messages"] = new JsonArray
            {
                new JsonObject
                {
                    ["role"] = "user",
                    ["content"] = new JsonObject
                    {
                        ["type"] = "text",
                        ["text"] = promptText,
                    },
                }
            },
            ["_meta"] = new JsonObject
            {
                ["com.arch.ecs/snippet"] = new JsonObject
                {
                    ["name"] = snip.Name,
                    ["steps"] = snip.Steps?.DeepClone() ?? new JsonArray(),
                },
            },
        };
        return true;
    }

    private static JsonObject SerializeToolSpec(AstraMcpToolDefinition t)
    {
        var obj = new JsonObject
        {
            ["name"] = t.Name,
            ["description"] = t.Description,
            ["inputSchema"] = t.InputSchema != null ? t.InputSchema.DeepClone() : AstraMcpToolDefinition.CreateEmptyObjectSchema(),
        };
        if (t.OutputSchema != null)
            obj["outputSchema"] = t.OutputSchema.DeepClone();

        var annotations = new JsonObject
        {
            ["readOnlyHint"] = !t.RequiresApproval,
        };
        if (t.RequiresApproval)
            annotations["destructiveHint"] = true;

        obj["annotations"] = annotations;
        obj["_meta"] = new JsonObject
        {
            ["com.arch.ecs/toolPolicy"] = new JsonObject
            {
                ["requiresApproval"] = t.RequiresApproval,
                ["asyncTask"] = t.IsAsyncTask,
                ["threadSafe"] = t.ThreadSafe,
            },
        };
        return obj;
    }

    private static int ScoreMatch(string q, string name, string category, string desc, string[] tags)
    {
        if (string.IsNullOrEmpty(q)) return 1;

        string n = name?.ToLowerInvariant() ?? "";
        if (n == q) return 100;
        if (n.StartsWith(q, StringComparison.Ordinal)) return 80;
        if (n.Contains(q, StringComparison.Ordinal)) return 60;

        if (tags != null)
        {
            for (int i = 0; i < tags.Length; i++)
            {
                string t = tags[i]?.ToLowerInvariant();
                if (string.IsNullOrEmpty(t)) continue;
                if (t == q) return 50;
                if (t.Contains(q, StringComparison.Ordinal)) return 35;
            }
        }

        if (category != null && category.ToLowerInvariant().Contains(q, StringComparison.Ordinal)) return 25;
        if (desc != null && desc.ToLowerInvariant().Contains(q, StringComparison.Ordinal)) return 15;
        return 0;
    }

    private void LoadSnippetsUnsafe(string filePath)
    {
        try
        {
            if (!File.Exists(filePath)) return;
            string json = File.ReadAllText(filePath);
            if (JsonNode.Parse(json) is not JsonArray arr) return;
            foreach (JsonNode item in arr)
            {
                if (item is not JsonObject o) continue;
                string name = o["name"]?.ToString();
                if (string.IsNullOrWhiteSpace(name) || o["steps"] is not JsonArray steps) continue;
                _snippets[name] = new AstraMcpSavedSnippet
                {
                    Name = name,
                    Description = o["description"]?.ToString() ?? "",
                    Steps = steps.DeepClone() as JsonArray,
                    Tags = ReadStringArray(o["tags"] as JsonArray),
                    ReturnVars = ReadStringArray(o["returnVars"] as JsonArray),
                };
            }
        }
        catch { }
    }

    private void SaveSnippetsUnsafe(string filePath)
    {
        try
        {
            string dir = Path.GetDirectoryName(filePath);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);

            var arr = new JsonArray();
            foreach (var kv in _snippets.OrderBy(k => k.Key, StringComparer.Ordinal))
            {
                var s = kv.Value;
                var o = new JsonObject
                {
                    ["name"] = s.Name,
                    ["description"] = s.Description ?? "",
                    ["steps"] = s.Steps?.DeepClone() ?? new JsonArray(),
                };
                if (s.Tags != null && s.Tags.Length > 0)
                {
                    var tArr = new JsonArray();
                    foreach (string t in s.Tags) tArr.Add(t);
                    o["tags"] = tArr;
                }
                if (s.ReturnVars != null && s.ReturnVars.Length > 0)
                {
                    var rArr = new JsonArray();
                    foreach (string r in s.ReturnVars) rArr.Add(r);
                    o["returnVars"] = rArr;
                }
                arr.Add(o);
            }

            string tmp = filePath + ".tmp";
            File.WriteAllText(tmp, arr.ToJsonString(PrettyJson));
            File.Move(tmp, filePath, overwrite: true);
        }
        catch { }
    }

    private static string[] ReadStringArray(JsonArray arr)
    {
        if (arr == null || arr.Count == 0) return Array.Empty<string>();
        var list = new List<string>(arr.Count);
        foreach (JsonNode n in arr)
        {
            string s = n?.ToString();
            if (!string.IsNullOrEmpty(s)) list.Add(s);
        }
        return list.ToArray();
    }
}
