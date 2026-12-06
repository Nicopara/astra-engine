#nullable enable
using System;
using System.Collections.Generic;

namespace Astra.UI;

public sealed class UIRoot : IDisposable
{
    private static readonly List<UIRoot> _activeRoots = new();
    public static IReadOnlyList<UIRoot> ActiveRoots
    {
        get
        {
            lock (_activeRoots) { return _activeRoots.ToArray(); }
        }
    }

    public static event Action<long, UIEventNative>? OnAnyUIEvent;

    private readonly long _nativeRootId;
    private readonly bool _ownsNativeRoot;
    private readonly Dictionary<long, UIPanel> _panelMap = new();
    private readonly List<UIComponent> _components = new();
    private readonly UIEventNative[] _eventBuffer = new UIEventNative[128];
    private bool _disposed;

    public long NativeRootId => _nativeRootId;
    public UIPanel RootPanel { get; }
    public int PanelCount => _panelMap.Count;

    public UIRoot(long existingNativeRootId, bool ownsNativeRoot = false)
    {
        _nativeRootId = existingNativeRootId;
        _ownsNativeRoot = ownsNativeRoot;
        long rootPanelId = 0;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                rootPanelId = AstraUINativeAbi.RootGetRootPanelFn(_nativeRootId);
            }
        }
        RootPanel = new UIPanel(this, rootPanelId);
        _panelMap[rootPanelId] = RootPanel;
        lock (_activeRoots) { _activeRoots.Add(this); }
    }

    public UIPanel? GetPanel(long nativeId) => _panelMap.TryGetValue(nativeId, out var p) ? p : null;
    public Func<string, bool>? SnapshotHandler { get; set; }

    public bool SaveSnapshot(string pngPath) => SnapshotHandler != null && SnapshotHandler(pngPath);

    public static UIRoot CreateHeadless(float width = 1280f, float height = 720f)
    {
        long id = 0;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                id = AstraUINativeAbi.CreateRootFn(0);
                AstraUINativeAbi.RootSetViewportSizeFn(id, width, height);
            }
        }
        return new UIRoot(id, ownsNativeRoot: true);
    }

    public void SetStylesheet(string css)
    {
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable)
            {
                return;
            }
            byte[] bytes = System.Text.Encoding.UTF8.GetBytes((css ?? string.Empty) + "\0");
            fixed (byte* ptr = bytes)
            {
                AstraUINativeAbi.RootSetStylesheetFn(_nativeRootId, ptr);
            }
        }
    }

    public void SetDebugOverlay(bool enabled)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetDebugFn != null)
            {
                AstraUINativeAbi.RootSetDebugFn(_nativeRootId, enabled ? 1 : 0);
            }
        }
    }

    public void SetWaterCursorEnabled(bool enabled)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetWaterCursorEnabledFn != null)
            {
                AstraUINativeAbi.RootSetWaterCursorEnabledFn(_nativeRootId, enabled ? 1 : 0);
            }
        }
    }

    public void SetWaterCursorQuality(int quality)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetWaterCursorQualityFn != null)
            {
                AstraUINativeAbi.RootSetWaterCursorQualityFn(_nativeRootId, quality);
            }
        }
    }

    public long HoveredPanelId
    {
        get
        {
            unsafe
            {
                if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.RootGetHoveredPanelFn == null)
                {
                    return 0;
                }
                return AstraUINativeAbi.RootGetHoveredPanelFn(_nativeRootId);
            }
        }
    }

    public string HoveredCursor
    {
        get
        {
            unsafe
            {
                if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.RootGetHoveredCursorFn == null)
                {
                    return "default";
                }
                byte[] buf = new byte[64];
                fixed (byte* ptr = buf)
                {
                    int len = AstraUINativeAbi.RootGetHoveredCursorFn(_nativeRootId, ptr, buf.Length);
                    return System.Text.Encoding.UTF8.GetString(buf, 0, Math.Clamp(len, 0, buf.Length - 1));
                }
            }
        }
    }

    public string HoveredPrompt
    {
        get
        {
            unsafe
            {
                if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.RootGetHoveredPromptFn == null)
                {
                    return string.Empty;
                }
                byte[] buf = new byte[256];
                fixed (byte* ptr = buf)
                {
                    int len = AstraUINativeAbi.RootGetHoveredPromptFn(_nativeRootId, ptr, buf.Length);
                    return System.Text.Encoding.UTF8.GetString(buf, 0, Math.Clamp(len, 0, buf.Length - 1));
                }
            }
        }
    }

    public void SetCssVar(string name, string value)
    {
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.RootSetCssVarFn == null)
            {
                return;
            }
            byte[] nBytes = System.Text.Encoding.UTF8.GetBytes((name ?? string.Empty) + "\0");
            byte[] vBytes = System.Text.Encoding.UTF8.GetBytes((value ?? string.Empty) + "\0");
            fixed (byte* nPtr = nBytes)
            fixed (byte* vPtr = vBytes)
            {
                AstraUINativeAbi.RootSetCssVarFn(_nativeRootId, nPtr, vPtr);
            }
        }
    }

    public void ClearCssVars()
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootClearCssVarsFn != null)
            {
                AstraUINativeAbi.RootClearCssVarsFn(_nativeRootId);
            }
        }
    }

    public void SetGlassMaterial(ulong materialRidId)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetGlassMaterialFn != null)
            {
                AstraUINativeAbi.RootSetGlassMaterialFn(_nativeRootId, materialRidId);
            }
        }
    }

    public void SetContentWarpMaterial(ulong materialRidId)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetContentWarpMaterialFn != null)
            {
                AstraUINativeAbi.RootSetContentWarpMaterialFn(_nativeRootId, materialRidId);
            }
        }
    }

    public void FocusPanel(UIPanel? panel)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootFocusPanelFn != null)
            {
                AstraUINativeAbi.RootFocusPanelFn(_nativeRootId, panel?.NativeId ?? 0);
            }
        }
    }

    public void SetScreenReaderTts(bool enabled)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.RootSetA11yTtsFn != null)
            {
                AstraUINativeAbi.RootSetA11yTtsFn(_nativeRootId, enabled ? 1 : 0);
            }
        }
    }

    public UIPanel CreatePanel()
    {
        long id = 0;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                id = AstraUINativeAbi.CreatePanelFn(_nativeRootId);
            }
        }
        var panel = new UIPanel(this, id);
        _panelMap[id] = panel;
        return panel;
    }

    public void RegisterComponent(UIComponent component)
    {
        if (!_components.Contains(component))
        {
            _components.Add(component);
        }
    }

    internal void UnregisterPanel(UIPanel panel)
    {
        _panelMap.Remove(panel.NativeId);
    }

    public void FeedMouseMove(float x, float y, int modifiers = 0)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.FeedMouseMoveFn(_nativeRootId, x, y, modifiers);
            }
        }
    }

    public void FeedMouseButton(float x, float y, int button, bool pressed, int modifiers = 0)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.FeedMouseButtonFn(_nativeRootId, x, y, button, pressed ? 1 : 0, modifiers);
            }
        }
    }

    public void FeedKey(int keycode, uint unicode, bool pressed, int modifiers = 0)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.FeedKeyFn(_nativeRootId, keycode, unicode, pressed ? 1 : 0, modifiers);
            }
        }
    }

    public void FeedPointerUV(float u, float v, float viewportWidth, float viewportHeight, int button = 0, bool pressed = false, bool hasButtonEvent = false)
    {
        float x = Math.Clamp(u, 0f, 1f) * viewportWidth;
        float y = Math.Clamp(v, 0f, 1f) * viewportHeight;
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable)
            {
                return;
            }
            AstraUINativeAbi.FeedMouseMoveFn(_nativeRootId, x, y, 0);
            if (hasButtonEvent)
            {
                AstraUINativeAbi.FeedMouseButtonFn(_nativeRootId, x, y, button, pressed ? 1 : 0, 0);
            }
        }
    }

    public void Tick(float dt)
    {
        for (int i = 0; i < _components.Count; i++)
        {
            _components[i].UpdateIfDirty();
        }

        foreach (UIPanel panel in _panelMap.Values)
        {
            panel.FlushStyle();
        }

        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable)
            {
                return;
            }
            AstraUINativeAbi.RootStepAndRenderFn(_nativeRootId, dt);

            fixed (UIEventNative* buf = _eventBuffer)
            {
                int count;
                while ((count = AstraUINativeAbi.PollEventsFn(_nativeRootId, buf, _eventBuffer.Length)) > 0)
                {
                    for (int i = 0; i < count; i++)
                    {
                        DispatchWithBubbling(_eventBuffer[i]);
                    }
                }
            }
        }
    }

    private void DispatchWithBubbling(in UIEventNative ev)
    {
        OnAnyUIEvent?.Invoke(_nativeRootId, ev);
        if (!_panelMap.TryGetValue(ev.TargetPanelId, out UIPanel? current))
        {
            return;
        }
        bool bubble = (UIEventType)ev.Type is UIEventType.Click or UIEventType.PointerDown or UIEventType.PointerUp or UIEventType.KeyDown or UIEventType.KeyUp;
        while (current != null)
        {
            current.DispatchEvent(ev);
            if (!bubble)
            {
                break;
            }
            current = current.Parent;
        }
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        lock (_activeRoots) { _activeRoots.Remove(this); }
        _panelMap.Clear();
        _components.Clear();
        unsafe
        {
            if (_ownsNativeRoot && AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.DestroyRootFn(_nativeRootId);
            }
        }
    }
}
