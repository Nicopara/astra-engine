#nullable enable
using System;
using System.Collections.Generic;
using System.Text.Json.Nodes;
using Astra.UI;

namespace Astra.Mcp;

/// <summary>
/// Engine-level MCP 2.0 (2026-07-28) &amp; Code Mode 2.0 provider for Astra.UI:
/// live Yoga layout tree inspection, CSS hot-patching, panel text updates,
/// and programmatic pointer/keyboard interaction.
/// </summary>
public static class AstraUiMcp
{
    private static bool _sseSubscribed;

    public static void Register(AstraMcpToolRegistry registry)
    {
        if (registry == null) return;

        if (!_sseSubscribed)
        {
            _sseSubscribed = true;
            UIRoot.OnAnyUIEvent += static (rootId, ev) =>
            {
                var type = (UIEventType)ev.Type;
                if (type is UIEventType.Click or UIEventType.Focus or UIEventType.Blur)
                {
                    AstraMcp.PublishEvent("notifications/astra_ui/event", new
                    {
                        rootId,
                        panelId = ev.TargetPanelId,
                        eventType = type.ToString(),
                        x = ev.X,
                        y = ev.Y,
                    });
                }
            };
        }

        registry.RegisterResource(new AstraMcpResourceDefinition(
            "arch://ui/tree",
            "Astra.UI Live Tree",
            "Live retained UIPanel tree, Yoga computed layout rects, and hover/active/focus state flags for all active UIRoots.",
            "application/json",
            () =>
            {
                var roots = new JsonArray();
                foreach (UIRoot root in UIRoot.ActiveRoots)
                {
                    roots.Add(new JsonObject
                    {
                        ["nativeRootId"] = root.NativeRootId,
                        ["tree"] = SerializePanel(root.RootPanel, 0, 16),
                    });
                }
                return new JsonObject { ["ok"] = true, ["roots"] = roots }.ToJsonString();
            },
            cacheTtlMs: 50,
            threadSafe: false));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_list_roots",
            "List all active Astra.UI UIRoot instances and their native root IDs and panel counts.",
            Schema(new JsonObject()),
            _ =>
            {
                var arr = new JsonArray();
                foreach (UIRoot root in UIRoot.ActiveRoots)
                {
                    arr.Add(new JsonObject
                    {
                        ["nativeRootId"] = root.NativeRootId,
                        ["panelCount"] = root.PanelCount,
                        ["rootChildren"] = root.RootPanel.Children.Count,
                    });
                }
                return AstraMcpToolResult.Complete(Ok(o => o["roots"] = arr));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "roots", "telemetry" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_get_tree",
            "Inspect the full retained UIPanel tree, Yoga computed layout rects, and hover/active/focus state flags.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId (defaults to first active UIRoot)"),
                ["maxDepth"] = Prop("integer", "Optional max recursion depth (default 16)"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                int maxDepth = args.TryGetPropertyValue("maxDepth", out var md) && md != null ? Math.Clamp(md.GetValue<int>(), 1, 64) : 16;
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["nativeRootId"] = root.NativeRootId;
                    o["tree"] = SerializePanel(root.RootPanel, 0, maxDepth);
                }));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "tree", "layout" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_find_panels",
            "Query active Astra.UI panels by tag, id, className, or textContains.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["tag"] = Prop("string", "Filter by element tag (e.g. button, div, label)"),
                ["id"] = Prop("string", "Filter by id attribute"),
                ["className"] = Prop("string", "Filter by CSS class substring"),
                ["textContains"] = Prop("string", "Filter by text substring"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                string? tag = args.TryGetPropertyValue("tag", out var tv) ? tv?.GetValue<string>() : null;
                string? id = args.TryGetPropertyValue("id", out var iv) ? iv?.GetValue<string>() : null;
                string? cls = args.TryGetPropertyValue("className", out var cv) ? cv?.GetValue<string>() : null;
                string? txt = args.TryGetPropertyValue("textContains", out var xv) ? xv?.GetValue<string>() : null;

                var matches = new JsonArray();
                CollectMatches(root.RootPanel, tag, id, cls, txt, matches);
                return AstraMcpToolResult.Complete(Ok(o => o["matches"] = matches));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "query", "search" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_set_stylesheet",
            "Live-patch the CSS stylesheet on an active Astra.UI UIRoot and re-run layout/paint.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["css"] = Prop("string", "Full CSS stylesheet text"),
            }, "css"),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                string css = args["css"]?.GetValue<string>() ?? string.Empty;
                root.SetStylesheet(css);
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => o["nativeRootId"] = root.NativeRootId));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "css", "hot_reload" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_set_text",
            "Update a UIPanel's text by panelId and tick the UIRoot.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["panelId"] = Prop("integer", "Target panel nativeId"),
                ["text"] = Prop("string", "New UTF-8 text"),
            }, "panelId", "text"),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                long pid = args["panelId"]!.GetValue<long>();
                UIPanel? panel = root.GetPanel(pid);
                if (panel == null) return AstraMcpToolResult.Complete(Err($"Panel {pid} not found."));
                panel.Text = args["text"]?.GetValue<string>() ?? string.Empty;
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => o["panelId"] = pid));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "text" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_click",
            "Simulate a real pointer move + click at the center of panelId (or explicit x, y) and tick UIRoot.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["panelId"] = Prop("integer", "Optional target panel nativeId"),
                ["x"] = Prop("number", "Optional explicit X coordinate"),
                ["y"] = Prop("number", "Optional explicit Y coordinate"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                if (!TryResolveCoords(root, args, out float x, out float y, out string? err))
                    return AstraMcpToolResult.Complete(Err(err!));
                root.FeedMouseMove(x, y);
                root.FeedMouseButton(x, y, 1, true);
                root.FeedMouseButton(x, y, 1, false);
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => { o["x"] = x; o["y"] = y; }));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "input", "click" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_hover",
            "Move the pointer to panelId center (or explicit x, y) to trigger :hover state and tick UIRoot.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["panelId"] = Prop("integer", "Optional target panel nativeId"),
                ["x"] = Prop("number", "Optional explicit X coordinate"),
                ["y"] = Prop("number", "Optional explicit Y coordinate"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                if (!TryResolveCoords(root, args, out float x, out float y, out string? err))
                    return AstraMcpToolResult.Complete(Err(err!));
                root.FeedMouseMove(x, y);
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => { o["x"] = x; o["y"] = y; }));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "input", "hover" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_type",
            "Send text characters or special key (Tab, ShiftTab, Enter, Backspace, Left, Up, Right, Down) to UIRoot.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["text"] = Prop("string", "Optional string of characters to type"),
                ["key"] = Prop("string", "Optional special key: Tab, ShiftTab, Enter, Backspace, Left, Up, Right, Down"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                if (args.TryGetPropertyValue("text", out var tv) && tv != null)
                {
                    foreach (char ch in tv.GetValue<string>())
                    {
                        root.FeedKey(0, ch, true);
                        root.FeedKey(0, ch, false);
                    }
                }
                if (args.TryGetPropertyValue("key", out var kv) && kv != null)
                {
                    string k = kv.GetValue<string>();
                    (int code, int mod) = k switch
                    {
                        "Tab" => (4194306, 0),
                        "ShiftTab" => (4194306, 1),
                        "Enter" => (4194309, 0),
                        "Backspace" => (4194308, 0),
                        "Left" => (4194319, 0),
                        "Up" => (4194320, 0),
                        "Right" => (4194321, 0),
                        "Down" => (4194322, 0),
                        _ => (0, 0),
                    };
                    if (code != 0)
                    {
                        root.FeedKey(code, 0, true, mod);
                        root.FeedKey(code, 0, false, mod);
                    }
                }
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => o["nativeRootId"] = root.NativeRootId));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "input", "keyboard" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_set_debug",
            "Toggle the live Astra.UI box-model debug overlay on an active UIRoot.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["enabled"] = Prop("boolean", "Enable or disable box-model overlay"),
            }, "enabled"),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                bool enabled = args["enabled"]?.GetValue<bool>() ?? false;
                root.SetDebugOverlay(enabled);
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o => o["debugOverlay"] = enabled));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "debug", "layout" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_set_css_var",
            "Set or override a runtime CSS custom property (--var) on an active UIRoot for instant theme switching.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["name"] = Prop("string", "CSS variable name (e.g. '--accent' or 'accent')"),
                ["value"] = Prop("string", "CSS value (e.g. '#38bdf8' or '12px')"),
            }, "name", "value"),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                string name = args["name"]?.GetValue<string>() ?? "";
                string value = args["value"]?.GetValue<string>() ?? "";
                root.SetCssVar(name, value);
                root.Tick(0.016f);
                return AstraMcpToolResult.Complete(Ok(o =>
                {
                    o["name"] = name;
                    o["value"] = value;
                }));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "css", "theme" }
        ));

        registry.RegisterTool(new AstraMcpToolDefinition(
            "ui_snapshot",
            "Capture the active Astra.UI root viewport to a PNG image for visual verification.",
            Schema(new JsonObject
            {
                ["rootId"] = Prop("integer", "Optional nativeRootId"),
                ["path"] = Prop("string", "Output PNG path (defaults to user://astra_ui_snapshot.png)"),
            }),
            args =>
            {
                UIRoot? root = ResolveRoot(args);
                if (root == null) return AstraMcpToolResult.Complete(Err("No active UIRoot found."));
                string path = args.TryGetPropertyValue("path", out var pv) && pv != null
                    ? pv.GetValue<string>()
                    : "user://astra_ui_snapshot.png";
                root.Tick(0.016f);
                bool saved = root.SaveSnapshot(path);
                if (!saved && Godot.Engine.GetMainLoop() is Godot.SceneTree tree && tree.Root != null)
                {
                    saved = TrySaveNodeSnapshot(tree.Root, root.NativeRootId, path);
                }
                return saved
                    ? AstraMcpToolResult.Complete(Ok(o => o["path"] = path))
                    : AstraMcpToolResult.Complete(Err($"Snapshot failed (headless or texture unavailable): {path}"));
            },
            category: "ui",
            tags: new[] { "ui", "astra_ui", "snapshot", "debug" }
        ));
    }

    private static bool TrySaveNodeSnapshot(Godot.Node node, long targetRootId, string path)
    {
        if (node is Godot.AstraUIRoot aui && (long)aui.GetRootId() == targetRootId)
        {
            return aui.SaveSnapshot(path);
        }
        int count = node.GetChildCount();
        for (int i = 0; i < count; i++)
        {
            if (TrySaveNodeSnapshot(node.GetChild(i), targetRootId, path))
            {
                return true;
            }
        }
        return false;
    }

    private static UIRoot? ResolveRoot(JsonObject args)
    {
        var roots = UIRoot.ActiveRoots;
        if (roots.Count == 0) return null;
        if (args.TryGetPropertyValue("rootId", out var rv) && rv != null)
        {
            long id = rv.GetValue<long>();
            foreach (UIRoot r in roots)
            {
                if (r.NativeRootId == id) return r;
            }
            return null;
        }
        return roots[0];
    }

    private static bool TryResolveCoords(UIRoot root, JsonObject args, out float x, out float y, out string? err)
    {
        x = 0f;
        y = 0f;
        err = null;
        if (args.TryGetPropertyValue("panelId", out var pv) && pv != null)
        {
            long pid = pv.GetValue<long>();
            UIPanel? panel = root.GetPanel(pid);
            if (panel == null)
            {
                err = $"Panel {pid} not found.";
                return false;
            }
            UILayoutRect rect = panel.GetLayoutRect();
            x = rect.X + rect.Width * 0.5f;
            y = rect.Y + rect.Height * 0.5f;
            return true;
        }
        if (args.TryGetPropertyValue("x", out var xv) && xv != null && args.TryGetPropertyValue("y", out var yv) && yv != null)
        {
            x = xv.GetValue<float>();
            y = yv.GetValue<float>();
            return true;
        }
        err = "Provide either panelId or x and y.";
        return false;
    }

    private static JsonObject SerializePanel(UIPanel panel, int depth, int maxDepth)
    {
        UILayoutRect rect = panel.GetLayoutRect();
        UIStateFlags flags = panel.GetStateFlags();
        var o = new JsonObject
        {
            ["nativeId"] = panel.NativeId,
            ["tag"] = panel.Tag,
            ["id"] = panel.IdAttr,
            ["classes"] = panel.Classes,
            ["text"] = panel.Text,
            ["role"] = panel.Role,
            ["ariaLabel"] = panel.AriaLabel,
            ["rect"] = new JsonObject
            {
                ["x"] = Math.Round(rect.X, 1),
                ["y"] = Math.Round(rect.Y, 1),
                ["width"] = Math.Round(rect.Width, 1),
                ["height"] = Math.Round(rect.Height, 1),
                ["scrollX"] = Math.Round(rect.ScrollX, 1),
                ["scrollY"] = Math.Round(rect.ScrollY, 1),
                ["contentWidth"] = Math.Round(rect.ContentWidth, 1),
                ["contentHeight"] = Math.Round(rect.ContentHeight, 1),
            },
            ["state"] = new JsonObject
            {
                ["hovered"] = (flags & UIStateFlags.Hovered) != 0,
                ["active"] = (flags & UIStateFlags.Active) != 0,
                ["focused"] = (flags & UIStateFlags.Focused) != 0,
            },
        };
        if (depth < maxDepth && panel.Children.Count > 0)
        {
            var kids = new JsonArray();
            for (int i = 0; i < panel.Children.Count; i++)
            {
                kids.Add(SerializePanel(panel.Children[i], depth + 1, maxDepth));
            }
            o["children"] = kids;
        }
        return o;
    }

    private static void CollectMatches(UIPanel panel, string? tag, string? id, string? cls, string? txt, JsonArray outArr)
    {
        bool ok = true;
        if (!string.IsNullOrEmpty(tag) && !string.Equals(panel.Tag, tag, StringComparison.OrdinalIgnoreCase)) ok = false;
        if (ok && !string.IsNullOrEmpty(id) && !string.Equals(panel.IdAttr, id, StringComparison.Ordinal)) ok = false;
        if (ok && !string.IsNullOrEmpty(cls) && !panel.Classes.Contains(cls, StringComparison.Ordinal)) ok = false;
        if (ok && !string.IsNullOrEmpty(txt) && !panel.Text.Contains(txt, StringComparison.OrdinalIgnoreCase)) ok = false;
        if (ok)
        {
            outArr.Add(SerializePanel(panel, 0, 0));
        }
        for (int i = 0; i < panel.Children.Count; i++)
        {
            CollectMatches(panel.Children[i], tag, id, cls, txt, outArr);
        }
    }

    private static JsonObject Schema(JsonObject props, params string[] required)
    {
        var req = new JsonArray();
        foreach (string r in required) req.Add(r);
        return new JsonObject { ["type"] = "object", ["properties"] = props, ["required"] = req };
    }

    private static JsonObject Prop(string type, string desc) => new() { ["type"] = type, ["description"] = desc };
    private static JsonObject Ok(Action<JsonObject> fill) { var o = new JsonObject { ["ok"] = true }; fill(o); return o; }
    private static JsonObject Err(string msg) => new() { ["ok"] = false, ["error"] = msg };
}
