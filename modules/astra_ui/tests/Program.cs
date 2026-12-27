using System;
using System.Reflection;
using System.Runtime.InteropServices;
using Astra.UI;

internal sealed class CounterComponent : UIComponent
{
    public int Count { get; set; }
    public int BuildCount { get; private set; }
    public int ClicksReceived { get; private set; }

    public CounterComponent(UIPanel host) : base(host) { }

    protected override int BuildHash() => Count;

    protected override void BuildRenderTree(RenderTreeBuilder b)
    {
        BuildCount++;
        b.OpenElement("div", "container");
        b.OpenElement("button", "btn");
        b.SetText($"Count: {Count}");
        b.OnClick(_ => ClicksReceived++);
        b.CloseElement();
        b.CloseElement();
    }
}

internal static class Program
{
    private static int _assertions;

    private static void Assert(bool cond, string msg)
    {
        if (!cond)
        {
            throw new InvalidOperationException("ASSERT FAILED: " + msg);
        }
        _assertions++;
    }

    public static int Main()
    {
        // The managed style struct must match AstraUIStyle in astra_ui_abi.h (ABI version 3: text_shadow_* at the end)
        Assert(Marshal.SizeOf<UIStyleNative>() == 620, $"UIStyleNative is {Marshal.SizeOf<UIStyleNative>()} bytes, AstraUIStyle is 620");
        Assert(Marshal.OffsetOf<UIStyleNative>("FontWeight") == 388, "FontWeight keeps its place in UIStyleNative");
        Assert(Marshal.OffsetOf<UIStyleNative>("TextShadowCount") == 392, "The text shadows follow FontWeight");
        Assert(Marshal.OffsetOf<UIStyleNative>("TextShadowColor") == 492, "The text shadow colors come last in UIStyleNative");
        Assert((int)typeof(UIStyleNative).GetField("FontWeight")!.GetValue(UIStyleNative.CreateDefault())! == 400, "Default font weight is normal (400)");
        UIStyleNative shadowed = UIStyleNative.CreateDefault();
        Assert(shadowed.TextShadowCount == 0, "No text shadow by default");
        for (int i = 0; i < UIStyleNative.MaxTextShadows; i++)
        {
            Assert(shadowed.AddTextShadow(i, 0f, 0f, new UIColor(0f, 0f, 0f)), $"Text shadow {i} fits");
        }
        Assert(!shadowed.AddTextShadow(0f, 0f, 0f, new UIColor(0f, 0f, 0f)) && shadowed.TextShadowCount == UIStyleNative.MaxTextShadows, "A text shadow past the limit is refused");
        FieldInfo? abiVersion = typeof(UIRoot).Assembly.GetType("Astra.UI.AstraUINativeAbi")!.GetField("ExpectedVersion", BindingFlags.NonPublic | BindingFlags.Static);
        Assert(abiVersion != null && (int)abiVersion.GetRawConstantValue()! == 3, "Managed runtime expects native ABI version 3");

        using var root = new UIRoot(existingNativeRootId: 0, ownsNativeRoot: false);
        var comp = new CounterComponent(root.RootPanel);

        // Initial build
        root.Tick(0.016f);
        Assert(comp.BuildCount == 1, "Initial BuildRenderTree should run once");
        Assert(root.RootPanel.Children.Count == 1, "Container mounted");
        Assert(root.RootPanel.Children[0].Children.Count == 1, "Button mounted");
        Assert(root.RootPanel.Children[0].Children[0].Text == "Count: 0", "Initial text");

        // Unchanged hash -> no rebuild
        root.Tick(0.016f);
        Assert(comp.BuildCount == 1, "BuildRenderTree must skip when BuildHash is unchanged");

        // Changed hash -> rebuild & reuse same panel instance
        UIPanel btnBefore = root.RootPanel.Children[0].Children[0];
        comp.Count = 42;
        root.Tick(0.016f);
        Assert(comp.BuildCount == 2, "BuildRenderTree should run on hash change");
        Assert(ReferenceEquals(btnBefore, root.RootPanel.Children[0].Children[0]), "Panel instance should be reused");
        Assert(btnBefore.Text == "Count: 42", "Text should update in place");

        // Verify Roslyn-generated .razor component on its own host panel
        UIPanel hudHost = root.CreatePanel();
        root.RootPanel.AddChild(hudHost);
        var hud = new Astra.UI.Tests.HudPanel(hudHost);
        root.Tick(0.016f);
        Assert(hudHost.Children.Count == 1, "HudPanel root div mounted");
        UIPanel hudDiv = hudHost.Children[0];
        Assert(hudDiv.Children.Count == 8, "HudPanel label + StatBadge + input + checkbox + slider + button + inline label + expr div mounted");
        Assert(hudDiv.Children[0].Text == "HP: 100. • @Pilot\n{\"ready\"}", "Razor binding and literal HTML entities");
        Assert(hudDiv.Children[1].Children[0].Children[0].Text == "Shield: 50", "Child StatBadge component prop binding");
        Assert(hudDiv.Children[2].IsTextInput && hudDiv.Children[2].Text == "Pilot", "Input @bind initial value");
        Assert(hudDiv.Children[5].Text == "Hit", "Razor button text");
        Assert(hudDiv.Children[5].CursorPrompt == "Deal Damage", "Razor data-prompt attribute");
        Assert(hudDiv.Children[6].Children[0].Text == "\u00A0", "Razor preserves an inline non-breaking space");
        Assert(hudDiv.Children[6].Children[1].Text == "&lt; → \n \"Ready\"", "Razor decodes entities once and escapes the generated string");
        Assert(hudDiv.Children[7].InlineCss == "width: 75.0%;", "Razor style=@($\"width: ...\") sets cascade InlineCss");
        Assert(hudDiv.Children[7].Children[0].Text == "100.0%", "Razor @(...) evaluates inline C# expression");
        Assert(Astra.UI.Tests.HudPanel.ScopedCss.Contains(".hud-card:hover"), "Scoped CSS embedded");

        // Verify two-way @bind on <input> + caret/selection/clipboard
        UIPanel input = hudDiv.Children[2];
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 0, Unicode = 'X' });
        Assert(hud.PlayerName == "PilotX", "Two-way @bind updates C# property");
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 4194319 }); // Left
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 0, Unicode = 'Z' });
        Assert(hud.PlayerName == "PilotZX", "Caret Left inserts before last char");
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 65, Modifiers = 2 }); // Ctrl+A
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 67, Modifiers = 2 }); // Ctrl+C
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 4194312 }); // Delete
        Assert(hud.PlayerName == "", "Ctrl+A + Delete clears input");
        input.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 86, Modifiers = 2 }); // Ctrl+V
        Assert(hud.PlayerName == "PilotZX", "Ctrl+C + Ctrl+V restores text");

        // Verify <checkbox @bind> toggle
        hudDiv.Children[3].Children[0].DispatchEvent(new UIEventNative { Type = (int)UIEventType.Click });
        Assert(hud.GodMode == true, "Checkbox @bind toggles bool property");

        // Verify UIVirtualList<T> windowing (1000 items -> only visible subset mounted)
        UIPanel vHost = root.RootPanel.AddChild(root.CreatePanel());
        var items = new string[1000];
        for (int i = 0; i < items.Length; i++) items[i] = $"Row {i}";
        var vlist = new UIVirtualList<string>(vHost)
        {
            Items = items,
            ItemHeight = 32f,
            ViewportHeight = 160f,
            Overscan = 2,
            RenderItem = (b, item, idx) => b.SetText(item),
        };
        vlist.StateHasChanged();
        root.Tick(0.016f);
        Assert(vHost.Children.Count == 1 && vHost.Children[0].Children.Count < 20, "VirtualList mounts only visible window + spacer");

        // Verify runtime CSS var + FocusPanel + A11y + FontPath APIs don't throw headless
        root.SetCssVar("--accent", "#38bdf8");
        root.ClearCssVars();
        root.SetScreenReaderTts(false);
        input.SetA11y("textbox", "Pilot Callsign");
        Assert(input.Role == "textbox" && input.AriaLabel == "Pilot Callsign", "A11y role and aria-label stored");
        input.SetFontPath("res://fonts/main.ttf");
        root.FocusPanel(input);

        // Verify fine-grained UISignal + UIComputed O(1) panel updates
        var hpSig = new UISignal<int>(100);
        var maxSig = new UISignal<int>(200);
        using var hpText = UIComputed<string>.From(hpSig, maxSig, (h, m) => $"{h}/{m}");
        UIPanel sigLabel = root.RootPanel.AddChild(root.CreatePanel());
        using IDisposable sigSub = hpText.Subscribe(t => sigLabel.Text = t);
        sigLabel.Text = hpText.Value;
        Assert(sigLabel.Text == "100/200", "UIComputed initial value");
        hpSig.Value = 75;
        Assert(sigLabel.Text == "75/200", "UISignal updates panel in O(1) without BuildRenderTree");

        // Verify multi-line <textarea> Enter + Up/Down caret
        UIPanel ta = root.RootPanel.AddChild(root.CreatePanel());
        ta.IsTextInput = true;
        ta.IsMultilineInput = true;
        ta.Text = "abc";
        ta.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 4194309 }); // Enter
        ta.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 0, Unicode = 'd' });
        Assert(ta.Text == "abc\nd", "Textarea Enter inserts newline");
        ta.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 4194320 }); // Up
        ta.DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 0, Unicode = '!' });
        Assert(ta.Text == "a!bc\nd", "Textarea Up moves caret to previous line");

        // Microbenchmark: 1000 UISignal updates + Tick frame time
        var benchSw = System.Diagnostics.Stopwatch.StartNew();
        for (int i = 0; i < 1000; i++)
        {
            hpSig.Value = i;
        }
        root.Tick(0.016f);
        benchSw.Stop();
        Assert(benchSw.ElapsedMilliseconds < 250, $"1000 UISignal updates + Tick took {benchSw.ElapsedMilliseconds}ms (<250ms)");

        Console.WriteLine($"AstraUITests: ALL PASSED ({_assertions} assertions, signal+tick bench: {benchSw.ElapsedMilliseconds}ms)");
        return 0;
    }
}
