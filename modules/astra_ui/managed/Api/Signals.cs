#nullable enable
using System;
using System.Collections.Generic;

namespace Astra.UI;

public interface IUISignal<out T>
{
    T Value { get; }
    IDisposable Subscribe(Action<T> listener);
}

public sealed class UISignal<T> : IUISignal<T>
{
    private T _value;
    private readonly List<Action<T>> _listeners = new();

    public UISignal(T initialValue)
    {
        _value = initialValue;
    }

    public T Value
    {
        get => _value;
        set
        {
            if (EqualityComparer<T>.Default.Equals(_value, value))
            {
                return;
            }
            _value = value;
            if (_listeners.Count == 0)
            {
                return;
            }
            Action<T>[] snapshot = _listeners.ToArray();
            for (int i = 0; i < snapshot.Length; i++)
            {
                snapshot[i](_value);
            }
        }
    }

    public IDisposable Subscribe(Action<T> listener)
    {
        if (!_listeners.Contains(listener))
        {
            _listeners.Add(listener);
        }
        return new Subscription(this, listener);
    }

    public IDisposable BindText(UIPanel panel, Func<T, string>? formatter = null)
    {
        panel.Text = formatter != null ? formatter(_value) : (_value?.ToString() ?? string.Empty);
        return Subscribe(v => panel.Text = formatter != null ? formatter(v) : (v?.ToString() ?? string.Empty));
    }

    private sealed class Subscription : IDisposable
    {
        private readonly UISignal<T> _owner;
        private readonly Action<T> _listener;
        private bool _disposed;

        public Subscription(UISignal<T> owner, Action<T> listener)
        {
            _owner = owner;
            _listener = listener;
        }

        public void Dispose()
        {
            if (_disposed) return;
            _disposed = true;
            _owner._listeners.Remove(_listener);
        }
    }
}

public sealed class UIComputed<T> : IUISignal<T>, IDisposable
{
    private readonly Func<T> _compute;
    private readonly UISignal<T> _inner;
    private readonly List<IDisposable> _sources = new();

    private UIComputed(Func<T> compute)
    {
        _compute = compute;
        _inner = new UISignal<T>(compute());
    }

    public T Value => _inner.Value;

    public IDisposable Subscribe(Action<T> listener) => _inner.Subscribe(listener);

    private void Recompute() => _inner.Value = _compute();

    public static UIComputed<T> From<A>(IUISignal<A> a, Func<A, T> fn)
    {
        var comp = new UIComputed<T>(() => fn(a.Value));
        comp._sources.Add(a.Subscribe(_ => comp.Recompute()));
        return comp;
    }

    public static UIComputed<T> From<A, B>(IUISignal<A> a, IUISignal<B> b, Func<A, B, T> fn)
    {
        var comp = new UIComputed<T>(() => fn(a.Value, b.Value));
        comp._sources.Add(a.Subscribe(_ => comp.Recompute()));
        comp._sources.Add(b.Subscribe(_ => comp.Recompute()));
        return comp;
    }

    public void Dispose()
    {
        foreach (IDisposable s in _sources) s.Dispose();
        _sources.Clear();
    }
}
