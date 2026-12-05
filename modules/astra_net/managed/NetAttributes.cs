using System;

namespace Astra.Net;

[AttributeUsage(AttributeTargets.Struct)]
public sealed class NetComponentAttribute : Attribute
{
    public new ushort TypeId { get; }
    public NetComponentAttribute(ushort typeId) => TypeId = typeId;
}

[AttributeUsage(AttributeTargets.Field)]
public sealed class NetQuantizeAttribute : Attribute
{
    public float Min { get; }
    public float Max { get; }
    public int Bits { get; }

    public NetQuantizeAttribute(float min, float max, int bits = 16)
    {
        Min = min;
        Max = max;
        Bits = bits;
    }
}
