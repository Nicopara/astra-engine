#nullable enable
using System;
using System.Collections.Generic;

namespace Astra.UI;

public sealed class Checkbox : UIComponent
{
    public bool Checked { get; set; }
    public string Label { get; set; } = string.Empty;
    public Action<bool>? OnCheckedChanged { get; set; }

    public Checkbox(UIPanel host) : base(host) { }

    protected override int BuildHash() => HashCode.Combine(Checked, Label);

    private void Toggle()
    {
        Checked = !Checked;
        OnCheckedChanged?.Invoke(Checked);
        StateHasChanged();
    }

    protected override void BuildRenderTree(RenderTreeBuilder b)
    {
        var rowStyle = UIStyleNative.CreateDefault();
        rowStyle.FlexDirection = (int)UIFlexDirection.Row;
        rowStyle.AlignItems = (int)UIAlign.Center;
        rowStyle.GapColumn = 8f;
        rowStyle.Focusable = 1;

        b.OpenElement("div", "chk-row");
        b.SetStyle(in rowStyle);
        b.OnClick(_ => Toggle());

        var boxStyle = UIStyleNative.CreateDefault();
        boxStyle.Width = UIValue.Px(20f);
        boxStyle.Height = UIValue.Px(20f);
        boxStyle.RadiusTopLeft = boxStyle.RadiusTopRight = boxStyle.RadiusBottomRight = boxStyle.RadiusBottomLeft = 4f;
        boxStyle.BorderLeft = boxStyle.BorderTop = boxStyle.BorderRight = boxStyle.BorderBottom = 1f;
        boxStyle.BorderColor = new UIColor(0.35f, 0.45f, 0.65f, 1f);
        boxStyle.BackgroundColor = Checked
            ? new UIColor(0.23f, 0.51f, 0.96f, 1f)
            : new UIColor(0.08f, 0.10f, 0.16f, 1f);
        boxStyle.TextAlign = (int)UITextAlign.Center;

        b.OpenElement("div", "chk-box");
        b.SetStyle(in boxStyle);
        b.SetText(Checked ? "x" : "");
        b.CloseElement();

        if (!string.IsNullOrEmpty(Label))
        {
            b.OpenElement("label", "chk-lbl");
            b.SetText(Label);
            b.CloseElement();
        }

        b.CloseElement();
    }
}

public sealed class Slider : UIComponent
{
    public float Min { get; set; } = 0f;
    public float Max { get; set; } = 100f;
    public float Value { get; set; } = 50f;
    public Action<float>? OnValueChanged { get; set; }

    public Slider(UIPanel host) : base(host) { }

    protected override int BuildHash() => HashCode.Combine(Min, Max, Value);

    protected override void BuildRenderTree(RenderTreeBuilder b)
    {
        float span = Math.Max(0.0001f, Max - Min);
        float pct = Math.Clamp((Value - Min) / span, 0f, 1f) * 100f;

        var trackStyle = UIStyleNative.CreateDefault();
        trackStyle.Height = UIValue.Px(16f);
        trackStyle.FlexGrow = 1f;
        trackStyle.BackgroundColor = new UIColor(0.09f, 0.11f, 0.18f, 1f);
        trackStyle.RadiusTopLeft = trackStyle.RadiusTopRight = trackStyle.RadiusBottomRight = trackStyle.RadiusBottomLeft = 8f;
        trackStyle.Overflow = (int)UIOverflow.Hidden;
        trackStyle.Focusable = 1;

        b.OpenElement("div", "sld-track");
        b.SetStyle(in trackStyle);
        b.OnClick(ev =>
        {
            UILayoutRect rect = Host.Children.Count > 0 ? Host.Children[0].GetLayoutRect() : default;
            if (rect.Width > 1f)
            {
                float t = Math.Clamp((ev.X - rect.X) / rect.Width, 0f, 1f);
                Value = Min + t * (Max - Min);
                OnValueChanged?.Invoke(Value);
                StateHasChanged();
            }
        });

        var fillStyle = UIStyleNative.CreateDefault();
        fillStyle.Width = UIValue.Percent(pct);
        fillStyle.Height = UIValue.Percent(100f);
        fillStyle.BackgroundColor = new UIColor(0.23f, 0.51f, 0.96f, 1f);

        b.OpenElement("div", "sld-fill");
        b.SetStyle(in fillStyle);
        b.CloseElement();

        b.CloseElement();
    }
}

public sealed class Select : UIComponent
{
    public string[] Options { get; set; } = Array.Empty<string>();
    public string Value { get; set; } = string.Empty;
    public bool IsOpen { get; private set; }
    public Action<string>? OnValueChanged { get; set; }

    public Select(UIPanel host) : base(host) { }

    protected override int BuildHash() => HashCode.Combine(Value, IsOpen, Options.Length);

    protected override void BuildRenderTree(RenderTreeBuilder b)
    {
        var wrapStyle = UIStyleNative.CreateDefault();
        wrapStyle.FlexDirection = (int)UIFlexDirection.Column;
        wrapStyle.PositionType = (int)UIPositionType.Relative;

        b.OpenElement("div", "sel-wrap");
        b.SetStyle(in wrapStyle);

        var headerStyle = UIStyleNative.CreateDefault();
        headerStyle.PaddingLeft = headerStyle.PaddingRight = UIValue.Px(10f);
        headerStyle.PaddingTop = headerStyle.PaddingBottom = UIValue.Px(8f);
        headerStyle.BackgroundColor = new UIColor(0.09f, 0.11f, 0.18f, 1f);
        headerStyle.BorderLeft = headerStyle.BorderTop = headerStyle.BorderRight = headerStyle.BorderBottom = 1f;
        headerStyle.BorderColor = new UIColor(0.30f, 0.38f, 0.52f, 1f);
        headerStyle.RadiusTopLeft = headerStyle.RadiusTopRight = headerStyle.RadiusBottomRight = headerStyle.RadiusBottomLeft = 6f;
        headerStyle.Focusable = 1;

        b.OpenElement("div", "sel-head");
        b.SetStyle(in headerStyle);
        b.SetText(string.IsNullOrEmpty(Value) && Options.Length > 0 ? Options[0] : Value);
        b.OnClick(_ =>
        {
            IsOpen = !IsOpen;
            StateHasChanged();
        });
        b.CloseElement();

        if (IsOpen && Options.Length > 0)
        {
            var menuStyle = UIStyleNative.CreateDefault();
            menuStyle.FlexDirection = (int)UIFlexDirection.Column;
            menuStyle.BackgroundColor = new UIColor(0.11f, 0.14f, 0.22f, 1f);
            menuStyle.BorderLeft = menuStyle.BorderTop = menuStyle.BorderRight = menuStyle.BorderBottom = 1f;
            menuStyle.BorderColor = new UIColor(0.30f, 0.38f, 0.52f, 1f);
            menuStyle.RadiusTopLeft = menuStyle.RadiusTopRight = menuStyle.RadiusBottomRight = menuStyle.RadiusBottomLeft = 6f;
            menuStyle.ZIndex = 100;

            b.OpenElement("div", "sel-menu");
            b.SetStyle(in menuStyle);
            for (int i = 0; i < Options.Length; i++)
            {
                string opt = Options[i];
                var itemStyle = UIStyleNative.CreateDefault();
                itemStyle.PaddingLeft = itemStyle.PaddingRight = UIValue.Px(10f);
                itemStyle.PaddingTop = itemStyle.PaddingBottom = UIValue.Px(6f);
                if (opt == Value)
                {
                    itemStyle.BackgroundColor = new UIColor(0.23f, 0.51f, 0.96f, 0.4f);
                }
                b.OpenElement("div", i);
                b.SetStyle(in itemStyle);
                b.SetText(opt);
                b.OnClick(_ =>
                {
                    Value = opt;
                    IsOpen = false;
                    OnValueChanged?.Invoke(opt);
                    StateHasChanged();
                });
                b.CloseElement();
            }
            b.CloseElement();
        }

        b.CloseElement();
    }
}

public class UIVirtualList<T> : UIComponent
{
    public IReadOnlyList<T> Items { get; set; } = Array.Empty<T>();
    public float ItemHeight { get; set; } = 36f;
    public float ViewportHeight { get; set; } = 320f;
    public int Overscan { get; set; } = 3;
    public string? ClassName { get; set; }
    public Action<RenderTreeBuilder, T, int>? RenderItem { get; set; }

    private float _scrollY;
    private int _lastFirst = -1;
    private int _lastLast = -1;

    public UIVirtualList(UIPanel host) : base(host) { }

    protected override void BuildRenderTree(RenderTreeBuilder b)
    {
        float itemH = Math.Max(4f, ItemHeight);
        float vpH = Math.Max(itemH, ViewportHeight);
        int count = Items?.Count ?? 0;

        int first = count == 0 ? 0 : Math.Max(0, (int)Math.Floor(_scrollY / itemH) - Overscan);
        int last = count == 0 ? 0 : Math.Min(count, (int)Math.Ceiling((_scrollY + vpH) / itemH) + Overscan);
        _lastFirst = first;
        _lastLast = last;

        var containerStyle = UIStyleNative.CreateDefault();
        containerStyle.FlexDirection = (int)UIFlexDirection.Column;
        containerStyle.Overflow = (int)UIOverflow.Scroll;
        containerStyle.Height = UIValue.Px(vpH);
        containerStyle.Width = UIValue.Percent(100f);

        b.OpenElement("div", "virtual-list");
        if (!string.IsNullOrEmpty(ClassName))
        {
            b.SetClass(ClassName);
        }
        b.SetStyle(in containerStyle);
        b.OnScroll(ev =>
        {
            _scrollY = Math.Max(0f, ev.Y);
            int nextFirst = count == 0 ? 0 : Math.Max(0, (int)Math.Floor(_scrollY / itemH) - Overscan);
            int nextLast = count == 0 ? 0 : Math.Min(count, (int)Math.Ceiling((_scrollY + vpH) / itemH) + Overscan);
            if (nextFirst != _lastFirst || nextLast != _lastLast)
            {
                StateHasChanged();
            }
        });

        if (first > 0)
        {
            var topStyle = UIStyleNative.CreateDefault();
            topStyle.Height = UIValue.Px(first * itemH);
            topStyle.FlexShrink = 0f;
            b.OpenElement("div", "vlist-top-spacer");
            b.SetStyle(in topStyle);
            b.CloseElement();
        }

        if (Items != null && RenderItem != null)
        {
            for (int i = first; i < last; i++)
            {
                b.OpenElement("div", i);
                RenderItem(b, Items[i], i);
                b.CloseElement();
            }
        }

        if (last < count)
        {
            var botStyle = UIStyleNative.CreateDefault();
            botStyle.Height = UIValue.Px((count - last) * itemH);
            botStyle.FlexShrink = 0f;
            b.OpenElement("div", "vlist-bottom-spacer");
            b.SetStyle(in botStyle);
            b.CloseElement();
        }

        b.CloseElement();
    }
}
