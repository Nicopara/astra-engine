#nullable enable
using System;
using System.Collections.Generic;

namespace Astra.UI;

public abstract class UIComponent
{
    private readonly UIPanel _host;
    private RenderNodeFrame? _previousTree;
    private int _lastHash;
    private bool _forceDirty = true;
    private readonly List<IDisposable> _signalSubs = new();

    protected UIPanel Host => _host;

    protected UIComponent(UIPanel host)
    {
        _host = host;
        _host.Root.RegisterComponent(this);
    }

    protected virtual int BuildHash() => 0;

    protected abstract void BuildRenderTree(RenderTreeBuilder builder);

    public void StateHasChanged() => _forceDirty = true;

    public void UpdateIfDirty()
    {
        int hash = BuildHash();
        if (!_forceDirty && hash == _lastHash && _previousTree != null)
        {
            return;
        }
        _forceDirty = false;
        _lastHash = hash;

        foreach (IDisposable sub in _signalSubs)
        {
            sub.Dispose();
        }
        _signalSubs.Clear();

        var builder = new RenderTreeBuilder();
        BuildRenderTree(builder);
        ReconcileChildren(_host, _previousTree?.Children, builder.RootFrame.Children);
        _previousTree = builder.RootFrame;
    }

    private void ReconcileChildren(
        UIPanel parentPanel,
        List<RenderNodeFrame>? oldList,
        List<RenderNodeFrame> newList)
    {
        int oldCount = oldList?.Count ?? 0;
        int newCount = newList.Count;
        int shared = Math.Min(oldCount, newCount);

        for (int i = 0; i < shared; i++)
        {
            RenderNodeFrame oldFrame = oldList![i];
            RenderNodeFrame newFrame = newList[i];
            if (oldFrame.Tag == newFrame.Tag && Equals(oldFrame.Key, newFrame.Key) && oldFrame.Panel != null)
            {
                newFrame.Panel = oldFrame.Panel;
                newFrame.ChildComponent = oldFrame.ChildComponent;
                ApplyFrame(newFrame);
                if (newFrame.ChildComponent != null)
                {
                    newFrame.ConfigureComponent?.Invoke(newFrame.ChildComponent);
                    newFrame.ChildComponent.StateHasChanged();
                }
                else
                {
                    ReconcileChildren(newFrame.Panel, oldFrame.Children, newFrame.Children);
                }
            }
            else
            {
                oldFrame.Panel?.Dispose();
                MountNewFrame(parentPanel, newFrame, i);
            }
        }

        for (int i = shared; i < oldCount; i++)
        {
            oldList![i].Panel?.Dispose();
        }

        for (int i = shared; i < newCount; i++)
        {
            MountNewFrame(parentPanel, newList[i], i);
        }
    }

    private void MountNewFrame(UIPanel parentPanel, RenderNodeFrame frame, int index)
    {
        UIPanel panel = parentPanel.Root.CreatePanel();
        frame.Panel = panel;
        ApplyFrame(frame);
        parentPanel.InsertChild(index, panel);
        if (frame.ComponentFactory != null)
        {
            frame.ChildComponent = frame.ComponentFactory(panel);
            frame.ConfigureComponent?.Invoke(frame.ChildComponent);
            frame.ChildComponent.UpdateIfDirty();
            return;
        }
        for (int i = 0; i < frame.Children.Count; i++)
        {
            MountNewFrame(panel, frame.Children[i], i);
        }
    }

    private void ApplyFrame(RenderNodeFrame frame)
    {
        UIPanel panel = frame.Panel!;
        panel.SetMeta(frame.Tag, frame.IdAttr, frame.Classes);
        if (frame.HasInlineStyle)
        {
            if (frame.IsTextInput)
            {
                frame.Style.Focusable = 1;
            }
            panel.SetStyle(in frame.Style);
        }
        else
        {
            panel.ClearInlineStyle();
        }
        panel.IsTextInput = frame.IsTextInput;
        panel.IsMultilineInput = frame.IsMultilineInput;
        if (!string.IsNullOrEmpty(frame.TexturePath))
        {
            panel.SetTexturePath(frame.TexturePath);
        }
        else if (frame.TextureRidId != 0)
        {
            panel.SetTexture(frame.TextureRidId);
        }
        panel.SetMaterial(frame.MaterialRidId);
        if (!string.IsNullOrEmpty(frame.Role) || !string.IsNullOrEmpty(frame.AriaLabel) || !string.IsNullOrEmpty(panel.Role) || !string.IsNullOrEmpty(panel.AriaLabel))
        {
            panel.SetA11y(frame.Role, frame.AriaLabel);
        }
        if (frame.CursorPrompt != null || panel.CursorPrompt != null)
        {
            panel.SetCursorPrompt(frame.CursorPrompt);
        }
        if (frame.InlineCss != null || !string.IsNullOrEmpty(panel.InlineCss))
        {
            panel.SetInlineCss(frame.InlineCss);
        }
        panel.Text = frame.Text;
        if (frame.SignalBindings != null)
        {
            foreach (Func<UIPanel, IDisposable> bind in frame.SignalBindings)
            {
                _signalSubs.Add(bind(panel));
            }
        }
        panel.OnClick = frame.OnClick;
        panel.OnPointerEnter = frame.OnPointerEnter;
        panel.OnPointerLeave = frame.OnPointerLeave;
        panel.OnScroll = frame.OnScroll;
        panel.OnValueChanged = frame.OnValueChanged;
    }
}
