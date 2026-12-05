using System;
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
    private static void Assert(bool cond, string msg)
    {
        if (!cond)
        {
            throw new InvalidOperationException("ASSERT FAILED: " + msg);
        }
    }

    public static int Main()
    {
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
        Assert(hudDiv.Children.Count == 6, "HudPanel label + StatBadge + input + checkbox + slider + button mounted");
        Assert(hudDiv.Children[0].Text == "HP: 100", "Razor @Health binding");
        Assert(hudDiv.Children[1].Children[0].Children[0].Text == "Shield: 50", "Child StatBadge component prop binding");
        Assert(hudDiv.Children[2].IsTextInput && hudDiv.Children[2].Text == "Pilot", "Input @bind initial value");
        Assert(hudDiv.Children[5].Text == "Hit", "Razor button text");
        Assert(Astra.UI.Tests.HudPanel.ScopedCss.Contains(".hud-card:hover"), "Scoped CSS embedded");

        // Verify two-way @bind on <input>
        hudDiv.Children[2].DispatchEvent(new UIEventNative { Type = (int)UIEventType.KeyDown, Keycode = 0, Unicode = 'X' });
        Assert(hud.PlayerName == "PilotX", "Two-way @bind updates C# property");

        // Verify <checkbox @bind> toggle
        hudDiv.Children[3].Children[0].DispatchEvent(new UIEventNative { Type = (int)UIEventType.Click });
        Assert(hud.GodMode == true, "Checkbox @bind toggles bool property");

        Console.WriteLine("AstraUITests: ALL PASSED");
        return 0;
    }
}
