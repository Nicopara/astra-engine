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
    private bool _hasInlineStructStyle;
    private bool _disposed;
    private int _caretIndex;
    private int _selectionAnchor = -1;
    private bool _inTextEdit;
    private static string _fallbackClipboard = string.Empty;

    public long NativeId => _nativeId;
    public UIRoot Root => _root;
    public UIPanel? Parent { get; private set; }
    public IReadOnlyList<UIPanel> Children => _children;
    public string Tag { get; private set; } = string.Empty;
    public string IdAttr { get; private set; } = string.Empty;
    public string Classes { get; private set; } = string.Empty;
    public string Role { get; private set; } = string.Empty;
    public string AriaLabel { get; private set; } = string.Empty;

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
            if (_inTextEdit)
            {
                _caretIndex = Math.Clamp(_caretIndex, 0, _text.Length);
                if (_selectionAnchor > _text.Length) _selectionAnchor = -1;
            }
            else
            {
                _caretIndex = _text.Length;
                _selectionAnchor = -1;
            }
            PushText();
            PushCaret();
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
    public bool IsMultilineInput { get; set; }
    public string? CursorPrompt { get; private set; }
    public string? InlineCss { get; private set; }

    public void SetInlineCss(string? css)
    {
        string next = css ?? string.Empty;
        if (InlineCss == next)
        {
            return;
        }
        InlineCss = next;
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.PanelSetInlineCssFn == null)
            {
                return;
            }
            byte[] bytes = System.Text.Encoding.UTF8.GetBytes(next + "\0");
            fixed (byte* ptr = bytes)
            {
                AstraUINativeAbi.PanelSetInlineCssFn(_root.NativeRootId, _nativeId, ptr);
            }
        }
    }

    public void SetCursorPrompt(string? prompt)
    {
        if (CursorPrompt == prompt)
        {
            return;
        }
        CursorPrompt = prompt;
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.PanelSetCursorPromptFn == null)
            {
                return;
            }
            byte[] bytes = System.Text.Encoding.UTF8.GetBytes((prompt ?? string.Empty) + "\0");
            fixed (byte* ptr = bytes)
            {
                AstraUINativeAbi.PanelSetCursorPromptFn(_root.NativeRootId, _nativeId, ptr);
            }
        }
    }

    public void Focus() => _root.FocusPanel(this);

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
        if (!_hasInlineStructStyle)
        {
            return;
        }
        _hasInlineStructStyle = false;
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

    public void SetA11y(string? role, string? ariaLabel)
    {
        Role = role ?? string.Empty;
        AriaLabel = ariaLabel ?? string.Empty;
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.PanelSetA11yFn == null)
            {
                return;
            }
            byte[] rBytes = Encoding.UTF8.GetBytes(Role + "\0");
            byte[] lBytes = Encoding.UTF8.GetBytes(AriaLabel + "\0");
            fixed (byte* rPtr = rBytes)
            fixed (byte* lPtr = lBytes)
            {
                AstraUINativeAbi.PanelSetA11yFn(_root.NativeRootId, _nativeId, rPtr, lPtr);
            }
        }
    }

    public void SetFontPath(string? resPath)
    {
        unsafe
        {
            if (!AstraUINativeAbi.IsAvailable || AstraUINativeAbi.PanelSetFontPathFn == null)
            {
                return;
            }
            byte[] bytes = Encoding.UTF8.GetBytes((resPath ?? string.Empty) + "\0");
            fixed (byte* ptr = bytes)
            {
                AstraUINativeAbi.PanelSetFontPathFn(_root.NativeRootId, _nativeId, ptr);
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
        _hasInlineStructStyle = true;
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
            case UIEventType.PointerDown:
                if (IsTextInput)
                {
                    HandleTextPointerDown(ev);
                }
                OnPointerDown?.Invoke(ev);
                break;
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

    private void PushCaret()
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.PanelSetCaretFn != null)
            {
                AstraUINativeAbi.PanelSetCaretFn(_root.NativeRootId, _nativeId, _caretIndex, _selectionAnchor);
            }
        }
    }

    private static void SetClipboard(string text)
    {
        _fallbackClipboard = text ?? string.Empty;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.ClipboardSetFn != null)
            {
                byte[] bytes = Encoding.UTF8.GetBytes(_fallbackClipboard + "\0");
                fixed (byte* ptr = bytes)
                {
                    AstraUINativeAbi.ClipboardSetFn(ptr);
                }
            }
        }
    }

    private static string GetClipboard()
    {
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.ClipboardGetFn != null)
            {
                byte* buf = stackalloc byte[4096];
                int len = AstraUINativeAbi.ClipboardGetFn(buf, 4096);
                return len > 0 ? Encoding.UTF8.GetString(buf, len) : string.Empty;
            }
        }
        return _fallbackClipboard;
    }

    private void ReplaceSelectionOrInsert(string insert)
    {
        int len = _text.Length;
        _caretIndex = Math.Clamp(_caretIndex, 0, len);
        int start = _selectionAnchor >= 0 ? Math.Clamp(Math.Min(_selectionAnchor, _caretIndex), 0, len) : _caretIndex;
        int end = _selectionAnchor >= 0 ? Math.Clamp(Math.Max(_selectionAnchor, _caretIndex), 0, len) : _caretIndex;
        string next = _text.Substring(0, start) + insert + _text.Substring(end);
        _caretIndex = start + insert.Length;
        _selectionAnchor = -1;
        _inTextEdit = true;
        try
        {
            Text = next;
        }
        finally
        {
            _inTextEdit = false;
        }
        OnValueChanged?.Invoke(_text);
    }

    private void HandleTextPointerDown(in UIEventNative ev)
    {
        int hit = _text.Length;
        unsafe
        {
            if (AstraUINativeAbi.IsAvailable && AstraUINativeAbi.PanelHitTestCharFn != null)
            {
                UILayoutRect rect = GetLayoutRect();
                hit = AstraUINativeAbi.PanelHitTestCharFn(_root.NativeRootId, _nativeId, ev.X - rect.X, ev.Y - rect.Y);
            }
        }
        bool shift = (ev.Modifiers & 1) != 0;
        if (shift && _selectionAnchor < 0)
        {
            _selectionAnchor = _caretIndex;
        }
        else if (!shift)
        {
            _selectionAnchor = -1;
        }
        _caretIndex = Math.Clamp(hit, 0, _text.Length);
        PushCaret();
    }

    private void MoveCaretVertical(int deltaLine, bool shift)
    {
        int len = _text.Length;
        _caretIndex = Math.Clamp(_caretIndex, 0, len);
        if (shift && _selectionAnchor < 0) _selectionAnchor = _caretIndex;
        else if (!shift) _selectionAnchor = -1;

        int lineStart = _text.LastIndexOf('\n', Math.Max(0, _caretIndex - 1));
        lineStart = lineStart < 0 ? 0 : lineStart + 1;
        int col = _caretIndex - lineStart;

        if (deltaLine < 0)
        {
            if (lineStart == 0) { _caretIndex = 0; PushCaret(); return; }
            int prevEnd = lineStart - 1;
            int prevStart = prevEnd > 0 ? _text.LastIndexOf('\n', prevEnd - 1) : -1;
            prevStart = prevStart < 0 ? 0 : prevStart + 1;
            _caretIndex = Math.Min(prevEnd, prevStart + col);
        }
        else
        {
            int lineEnd = _text.IndexOf('\n', _caretIndex);
            if (lineEnd < 0) { _caretIndex = len; PushCaret(); return; }
            int nextStart = lineEnd + 1;
            int nextEnd = _text.IndexOf('\n', nextStart);
            if (nextEnd < 0) nextEnd = len;
            _caretIndex = Math.Min(nextEnd, nextStart + col);
        }
        PushCaret();
    }

    private void HandleTextInputKey(in UIEventNative ev)
    {
        bool shift = (ev.Modifiers & 1) != 0;
        bool ctrl = (ev.Modifiers & 2) != 0;
        int len = _text.Length;
        _caretIndex = Math.Clamp(_caretIndex, 0, len);

        if (ctrl)
        {
            // Godot Key::A=65, Key::C=67, Key::V=86, Key::X=88
            if (ev.Keycode == 65 || ev.Keycode == 'a')
            {
                _selectionAnchor = 0;
                _caretIndex = len;
                PushCaret();
                return;
            }
            if (ev.Keycode == 67 || ev.Keycode == 'c')
            {
                if (_selectionAnchor >= 0 && _selectionAnchor != _caretIndex)
                {
                    int s0 = Math.Clamp(Math.Min(_selectionAnchor, _caretIndex), 0, len);
                    int s1 = Math.Clamp(Math.Max(_selectionAnchor, _caretIndex), 0, len);
                    SetClipboard(_text.Substring(s0, s1 - s0));
                }
                return;
            }
            if (ev.Keycode == 88 || ev.Keycode == 'x')
            {
                if (_selectionAnchor >= 0 && _selectionAnchor != _caretIndex)
                {
                    int s0 = Math.Clamp(Math.Min(_selectionAnchor, _caretIndex), 0, len);
                    int s1 = Math.Clamp(Math.Max(_selectionAnchor, _caretIndex), 0, len);
                    SetClipboard(_text.Substring(s0, s1 - s0));
                    ReplaceSelectionOrInsert(string.Empty);
                }
                return;
            }
            if (ev.Keycode == 86 || ev.Keycode == 'v')
            {
                string clip = GetClipboard();
                if (!string.IsNullOrEmpty(clip))
                {
                    string clean = IsMultilineInput ? clip.Replace("\r", string.Empty) : clip.Replace("\r", string.Empty).Replace("\n", string.Empty);
                    ReplaceSelectionOrInsert(clean);
                }
                return;
            }
        }

        if (IsMultilineInput)
        {
            if (ev.Keycode == 4194320) { MoveCaretVertical(-1, shift); return; }
            if (ev.Keycode == 4194322) { MoveCaretVertical(1, shift); return; }
            if (ev.Keycode == 4194309) { ReplaceSelectionOrInsert("\n"); return; }
        }

        // Godot Key::LEFT=4194319, RIGHT=4194321, HOME=4194317, END=4194318
        if (ev.Keycode == 4194319)
        {
            if (shift && _selectionAnchor < 0) _selectionAnchor = _caretIndex;
            else if (!shift) _selectionAnchor = -1;
            _caretIndex = Math.Max(0, _caretIndex - 1);
            PushCaret();
            return;
        }
        if (ev.Keycode == 4194321)
        {
            if (shift && _selectionAnchor < 0) _selectionAnchor = _caretIndex;
            else if (!shift) _selectionAnchor = -1;
            _caretIndex = Math.Min(len, _caretIndex + 1);
            PushCaret();
            return;
        }
        if (ev.Keycode == 4194317)
        {
            if (shift && _selectionAnchor < 0) _selectionAnchor = _caretIndex;
            else if (!shift) _selectionAnchor = -1;
            _caretIndex = 0;
            PushCaret();
            return;
        }
        if (ev.Keycode == 4194318)
        {
            if (shift && _selectionAnchor < 0) _selectionAnchor = _caretIndex;
            else if (!shift) _selectionAnchor = -1;
            _caretIndex = len;
            PushCaret();
            return;
        }

        // Godot Key::BACKSPACE = 4194308, ASCII BS = 8
        if (ev.Keycode == 4194308 || ev.Keycode == 8)
        {
            if (_selectionAnchor >= 0 && _selectionAnchor != _caretIndex)
            {
                ReplaceSelectionOrInsert(string.Empty);
            }
            else if (_caretIndex > 0)
            {
                string next = _text.Remove(_caretIndex - 1, 1);
                _caretIndex--;
                _inTextEdit = true;
                try { Text = next; } finally { _inTextEdit = false; }
                OnValueChanged?.Invoke(_text);
            }
            return;
        }

        // Godot Key::KEY_DELETE = 4194312
        if (ev.Keycode == 4194312)
        {
            if (_selectionAnchor >= 0 && _selectionAnchor != _caretIndex)
            {
                ReplaceSelectionOrInsert(string.Empty);
            }
            else if (_caretIndex < len)
            {
                _inTextEdit = true;
                try { Text = _text.Remove(_caretIndex, 1); } finally { _inTextEdit = false; }
                OnValueChanged?.Invoke(_text);
            }
            return;
        }

        if (ev.Unicode >= 32 && ev.Unicode != 127)
        {
            ReplaceSelectionOrInsert(char.ConvertFromUtf32((int)ev.Unicode));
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
