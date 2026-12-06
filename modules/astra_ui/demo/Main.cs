using Godot;
using Astra.UI;

namespace Astra.UI.Demo;

public partial class Main : AstraUIRoot
{
    private UIRoot? _ui;
    private DemoHud? _hud;

    public override void _Ready()
    {
        _ui = new UIRoot((long)GetRootId(), ownsNativeRoot: false);
        SetWaterCursorEnabled(true);
        _ui.SetStylesheet(DemoHud.ScopedCss);
        _hud = new DemoHud(_ui.RootPanel);
        _ui.Tick(0f);

        UIPanel screen = _ui.RootPanel.Children[0];
        UIPanel card = screen.Children[0];
        UILayoutRect cardRect = card.GetLayoutRect();
        if (cardRect.Width < 400f || cardRect.Height <= 0f)
        {
            GD.PushError($"AstraUIDemo: unexpected Yoga layout rect {cardRect.Width}x{cardRect.Height}");
            GetTree().Quit(1);
            return;
        }

        // Verify native hit-testing & click dispatch on .demo-btn (index 3)
        UIPanel btn = card.Children[3];
        UILayoutRect btnRect = btn.GetLayoutRect();
        float bx = btnRect.X + btnRect.Width * 0.5f;
        float by = btnRect.Y + btnRect.Height * 0.5f;
        _ui.FeedMouseMove(bx, by);
        if (_ui.HoveredCursor != "pointer" || _ui.HoveredPrompt != "Increment Clicks")
        {
            GD.PushError($"AstraUIDemo: expected pointer / 'Increment Clicks', got '{_ui.HoveredCursor}' / '{_ui.HoveredPrompt}'");
            GetTree().Quit(1);
            return;
        }
        _ui.FeedMouseButton(bx, by, 1, true);
        _ui.FeedMouseButton(bx, by, 1, false);
        _ui.Tick(0.016f);

        if (_hud.Clicks != 1)
        {
            GD.PushError($"AstraUIDemo: expected Clicks == 1 after native hit-test click, got {_hud.Clicks}");
            GetTree().Quit(1);
            return;
        }
        GD.Print($"AstraUIDemo: verified card={cardRect.Width}x{cardRect.Height}, hover+click Clicks={_hud.Clicks}");
    }

    public override void _Process(double delta)
    {
        _ui?.Tick((float)delta);
    }

    public override void _ExitTree()
    {
        _ui?.Dispose();
        _ui = null;
    }
}
