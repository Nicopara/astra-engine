#nullable enable
using System;
using System.Collections.Generic;
using System.Text;

namespace Astra.UI;

public class UIPanel : IDisposable
{
    private readonly UIRoot _root;
    private readonly long _nativeId;
    private readonly List<UIPanel> _children = new();
    private UIStyleNative _style = UIStyleNative.CreateDefault();
    private string _text = string.Empty;
    private bool _styleDirty;
    private bool _disposed;

    public long NativeId => _nativeId;
    public UIRoot Root => _root;
    public UIPanel? Parent { get; private set; }
    public IReadOnlyList<UIPanel> Children => _children;
    public string Tag { get; private set; } = string.Empty;
    public string IdAttr { get; private set; } = string.Empty;
    public string Classes { get; private set; } = string.Empty;

    public ref UIStyleNative Style
    {
        get
        {
            _styleDirty = true;
            return ref _style;
        }
    }

    public string Text
    {
        get => _text;
        set
        {
            string next = value ?? string.Empty;
            if (_text == next)
            {
                return;
            }
            _text = next;
            PushText();
        }
    }

    public Action<UIEventNative>? OnClick { get; set; }
    public Action<UIEventNative>? OnPointerEnter { get; set; }
    public Action<UIEventNative>? OnPointerLeave { get; set; }
    public Action<UIEventNative>? OnPointerDown { get; set; }
    public Action<UIEventNative>? OnPointerUp { get; set; }
    public Action<UIEventNative>? OnScroll { get; set; }
    public Action<UIEventNative>? OnFocus { get; set; }
    public Action<UIEventNative>? OnBlur { get; set; }
    public Action<UIEventNative>? OnKeyDown { get; set; }
    public Action<UIEventNative>? OnKeyUp { get; set; }
    public Action<string>? OnValueChanged { get; set; }
    public bool IsTextInput { get; set; }

    internal UIPanel(UIRoot root, long nativeId)
    {
        _root = root;
        _nativeId = nativeId;
    }

    public UIPanel AddChild(UIPanel child)
    {
        if (child.Parent == this)
        {
            return child;
        }
        child.Parent?.RemoveChild(child);
        _children.Add(child);
        child.Parent = this;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelAppendChildFn(_root.NativeRootId, _nativeId, child._nativeId);
            }
        }
        return child;
    }

    public void InsertChild(int index, UIPanel child)
    {
        if (child.Parent == this)
        {
            return;
        }
        child.Parent?.RemoveChild(child);
        int clamped = Math.Clamp(index, 0, _children.Count);
        _children.Insert(clamped, child);
        child.Parent = this;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelInsertChildFn(_root.NativeRootId, _nativeId, child._nativeId, clamped);
            }
        }
    }

    public void RemoveChild(UIPanel child)
    {
        if (child.Parent != this)
        {
            return;
        }
        _children.Remove(child);
        child.Parent = null;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelRemoveChildFn(_root.NativeRootId, _nativeId, child._nativeId);
            }
        }
    }

    public void SetMeta(string tag, string? idAttr, string? classes)
    {
        Tag = tag ?? string.Empty;
        IdAttr = idAttr ?? string.Empty;
        Classes = classes ?? string.Empty;
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable)
            {
                return;
            }
            byte[] tBytes = Encoding.UTF8.GetBytes((tag ?? string.Empty) + "\0");
            byte[] iBytes = Encoding.UTF8.GetBytes((idAttr ?? string.Empty) + "\0");
            byte[] cBytes = Encoding.UTF8.GetBytes((classes ?? string.Empty) + "\0");
            fixed (byte* pt = tBytes)
            fixed (byte* pi = iBytes)
            fixed (byte* pc = cBytes)
            {
                AstraUINativeAbi.PanelSetMetaFn(_root.NativeRootId, _nativeId, pt, pi, pc);
            }
        }
    }

    public void ClearInlineStyle()
    {
        _styleDirty = false;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelClearInlineStyleFn(_root.NativeRootId, _nativeId);
            }
        }
    }

    public void SetTexture(ulong textureRidId)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelSetTextureFn(_root.NativeRootId, _nativeId, textureRidId);
            }
        }
    }

    public void SetTexturePath(string? resPath)
    {
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.PanelSetTexturePathFn == null)
            {
                return;
            }
            byte[] bytes = Encoding.UTF8.GetBytes((resPath ?? string.Empty) + "\0");
            fixed (byte* ptr = bytes)
            {
                AstraUINativeAbi.PanelSetTexturePathFn(_root.NativeRootId, _nativeId, ptr);
            }
        }
    }

    public void SetMaterial(ulong materialRidId)
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelSetMaterialFn(_root.NativeRootId, _nativeId, materialRidId);
            }
        }
    }

    public void SetStyle(in UIStyleNative style)
    {
        _style = style;
        _styleDirty = true;
        FlushStyle();
    }

    public void FlushStyle()
    {
        if (!_styleDirty)
        {
            return;
        }
        _styleDirty = false;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                fixed (UIStyleNative* ptr = &_style)
                {
                    AstraUINativeAbi.PanelSetStyleFn(_root.NativeRootId, _nativeId, ptr);
                }
            }
        }
    }

    private unsafe void PushText()
    {
        if (!AstraUINativeAbi.IsAvailable)
        {
            return;
        }
        if (string.IsNullOrEmpty(_text))
        {
            byte zero = 0;
            AstraUINativeAbi.PanelSetTextFn(_root.NativeRootId, _nativeId, &zero);
            return;
        }
        int maxBytes = Encoding.UTF8.GetMaxByteCount(_text.Length) + 1;
        Span<byte> span = maxBytes <= 512 ? stackalloc byte[maxBytes] : new byte[maxBytes];
        int written = Encoding.UTF8.GetBytes(_text, span.Slice(0, maxBytes - 1));
        span[written] = 0;
        fixed (byte* dst = span)
        {
            AstraUINativeAbi.PanelSetTextFn(_root.NativeRootId, _nativeId, dst);
        }
    }

    public UILayoutRect GetLayoutRect()
    {
        UILayoutRect rect = default;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable)
            {
                AstraUINativeAbi.PanelGetLayoutRectFn(_root.NativeRootId, _nativeId, &rect);
            }
        }
        return rect;
    }

    public UIStateFlags GetStateFlags()
    {
        unsafe
        {
            return AstraUINativeAbi.IsAvailable
                ? (UIStateFlags)AstraUINativeAbi.PanelGetStateFlagsFn(_root.NativeRootId, _nativeId)
                : UIStateFlags.None;
        }
    }

    public void DispatchEvent(in UIEventNative ev)
    {
        switch ((UIEventType)ev.Type)
        {
            case UIEventType.Click: OnClick?.Invoke(ev); break;
            case UIEventType.PointerEnter: OnPointerEnter?.Invoke(ev); break;
            case UIEventType.PointerLeave: OnPointerLeave?.Invoke(ev); break;
            case UIEventType.PointerDown: OnPointerDown?.Invoke(ev); break;
            case UIEventType.PointerUp: OnPointerUp?.Invoke(ev); break;
            case UIEventType.Scroll: OnScroll?.Invoke(ev); break;
            case UIEventType.Focus: OnFocus?.Invoke(ev); break;
            case UIEventType.Blur: OnBlur?.Invoke(ev); break;
            case UIEventType.KeyDown:
                if (IsTextInput)
                {
                    HandleTextInputKey(ev);
                }
                OnKeyDown?.Invoke(ev);
                break;
            case UIEventType.KeyUp: OnKeyUp?.Invoke(ev); break;
        }
    }

    private void HandleTextInputKey(in UIEventNative ev)
    {
        // Godot Key::BACKSPACE = 4194308, ASCII BS = 8
        if (ev.Keycode == 4194308 || ev.Keycode == 8)
        {
            if (_text.Length > 0)
            {
                Text = _text.Substring(0, _text.Length - 1);
                OnValueChanged?.Invoke(_text);
            }
            return;
        }
        if (ev.Unicode >= 32 && ev.Unicode != 127)
        {
            Text = _text + char.ConvertFromUtf32((int)ev.Unicode);
            OnValueChanged?.Invoke(_text);
        }
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        Parent?.RemoveChild(this);
        foreach (UIPanel child in _children.ToArray())
        {
            child.Dispose();
        }
        _root.UnregisterPanel(this);
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && _nativeId != _root.RootPanel.NativeId)
            {
                AstraUINativeAbi.DestroyPanelFn(_root.NativeRootId, _nativeId);
            }
        }
    }
}
