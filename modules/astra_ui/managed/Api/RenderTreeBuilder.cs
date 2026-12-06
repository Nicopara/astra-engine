#nullable enable
using System;
using System.Collections.Generic;

namespace Astra.UI;

internal sealed class RenderNodeFrame
{
    public string Tag = string.Empty;
    public string? IdAttr;
    public string? Classes;
    public bool HasInlineStyle;
    public bool IsTextInput;
    public bool IsMultilineInput;
    public ulong TextureRidId;
    public string? TexturePath;
    public ulong MaterialRidId;
    public string? Role;
    public string? AriaLabel;
    public string? CursorPrompt;
    public string? InlineCss;
    public object? Key;
    public UIPanel? Panel;
    public UIComponent? ChildComponent;
    public Action<UIComponent>? ConfigureComponent;
    public Func<UIPanel, UIComponent>? ComponentFactory;
    public UIStyleNative Style = UIStyleNative.CreateDefault();
    public string Text = string.Empty;
    public Action<UIEventNative>? OnClick;
    public Action<UIEventNative>? OnPointerEnter;
    public Action<UIEventNative>? OnPointerLeave;
    public Action<UIEventNative>? OnScroll;
    public Action<string>? OnValueChanged;
    public List<Func<UIPanel, IDisposable>>? SignalBindings;
    public readonly List<RenderNodeFrame> Children = new();
}

public sealed class RenderTreeBuilder
{
    private readonly Stack<RenderNodeFrame> _stack = new();
    internal RenderNodeFrame RootFrame { get; } = new() { Tag = "root" };

    public RenderTreeBuilder()
    {
        _stack.Push(RootFrame);
    }

    public void OpenElement(string tag, object? key = null)
    {
        var frame = new RenderNodeFrame
        {
            Tag = tag,
            Key = key,
            IsTextInput = string.Equals(tag, "input", StringComparison.OrdinalIgnoreCase) || string.Equals(tag, "textarea", StringComparison.OrdinalIgnoreCase),
            IsMultilineInput = string.Equals(tag, "textarea", StringComparison.OrdinalIgnoreCase),
        };
        if (frame.IsTextInput || string.Equals(tag, "button", StringComparison.OrdinalIgnoreCase))
        {
            frame.Style.Focusable = 1;
        }
        _stack.Peek().Children.Add(frame);
        _stack.Push(frame);
    }

    public void MountComponent<T>(object? key, Action<T>? configure = null) where T : UIComponent
    {
        var frame = new RenderNodeFrame
        {
            Tag = typeof(T).FullName ?? typeof(T).Name,
            Key = key,
            ComponentFactory = static host => (UIComponent)Activator.CreateInstance(typeof(T), host)!,
            ConfigureComponent = configure == null ? null : c => configure((T)c),
        };
        _stack.Peek().Children.Add(frame);
    }

    public void SetId(string? id) => _stack.Peek().IdAttr = id;
    public void SetClass(string? classes) => _stack.Peek().Classes = classes;

    public void SetStyle(in UIStyleNative style)
    {
        var f = _stack.Peek();
        f.Style = style;
        f.HasInlineStyle = true;
    }

    public void SetText(string? text)
    {
        _stack.Peek().Text = text ?? string.Empty;
    }

    public void SetTexture(ulong textureRidId) => _stack.Peek().TextureRidId = textureRidId;
    public void SetTexturePath(string? resPath) => _stack.Peek().TexturePath = resPath;
    public void SetMaterial(ulong materialRidId) => _stack.Peek().MaterialRidId = materialRidId;
    public void SetA11y(string? role, string? ariaLabel)
    {
        var f = _stack.Peek();
        f.Role = role;
        f.AriaLabel = ariaLabel;
    }

    public void SetCursorPrompt(string? prompt)
    {
        _stack.Peek().CursorPrompt = prompt;
    }

    public void SetInlineCss(string? css)
    {
        _stack.Peek().InlineCss = css;
    }

    public void OnClick(Action<UIEventNative> handler) => _stack.Peek().OnClick = handler;
    public void OnPointerEnter(Action<UIEventNative> handler) => _stack.Peek().OnPointerEnter = handler;
    public void OnPointerLeave(Action<UIEventNative> handler) => _stack.Peek().OnPointerLeave = handler;
    public void OnScroll(Action<UIEventNative> handler) => _stack.Peek().OnScroll = handler;
    public void OnValueChanged(Action<string> handler) => _stack.Peek().OnValueChanged = handler;

    public void BindText<T>(IUISignal<T> signal, Func<T, string>? formatter = null)
    {
        var f = _stack.Peek();
        f.SignalBindings ??= new List<Func<UIPanel, IDisposable>>();
        f.SignalBindings.Add(panel =>
        {
            panel.Text = formatter != null ? formatter(signal.Value) : (signal.Value?.ToString() ?? string.Empty);
            return signal.Subscribe(v => panel.Text = formatter != null ? formatter(v) : (v?.ToString() ?? string.Empty));
        });
    }

    public void CloseElement()
    {
        if (_stack.Count > 1)
        {
            _stack.Pop();
        }
    }
}
