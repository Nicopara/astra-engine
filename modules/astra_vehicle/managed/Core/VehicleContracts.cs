#nullable enable

using System;
using System.Numerics;

namespace Astra.Vehicles;

/// <summary>
/// Shared data types of the buildable-vehicle system. Everything in this module is plain C# on
/// System.Numerics with no Godot type, so the console test (Tools/VehicleBuilderTests) compiles the same
/// files as the game does.
///
/// Frames: a part's local frame has +Y up and +Z forward. A box part's origin is the centre of its
/// bottom face. A wheel's origin is its axle centre and its axle runs along the part's local X. The
/// vehicle frame is the root plate's frame: +Z forward, +Y up, +X to the vehicle's left, which is the
/// convention VehicleBody3D uses.
///
/// Sockets: a socket's -Z is the direction it points to and its +Y is its up. A host socket points
/// away from its part's surface; a part's Root socket points from the part towards the host it is
/// attached to. A part is mated so that its Root frame equals the host socket's frame turned by 180
/// degrees around the socket's up, plus any extra quarter turns chosen by the player.
/// </summary>
public static class VehicleFrame
{
    public static readonly Vector3 Up = Vector3.UnitY;
    public static readonly Vector3 Forward = Vector3.UnitZ;
    public static readonly Vector3 Left = Vector3.UnitX;

    /// <summary>The unit vector a face points along, in the frame it is named in.</summary>
    public static Vector3 Direction(VehicleFace face) => face switch
    {
        VehicleFace.Up => Vector3.UnitY,
        VehicleFace.Down => -Vector3.UnitY,
        VehicleFace.Forward => Vector3.UnitZ,
        VehicleFace.Back => -Vector3.UnitZ,
        VehicleFace.Left => Vector3.UnitX,
        _ => -Vector3.UnitX,
    };

    /// <summary>
    /// The rotation of a socket frame whose -Z points along <paramref name="minusZ"/> and whose +Y is
    /// <paramref name="up"/>. The two must not be parallel; the up is corrected if they are not exactly
    /// perpendicular.
    /// </summary>
    public static Quaternion FaceRotation(Vector3 minusZ, Vector3 up)
    {
        Vector3 z = -minusZ;
        if (z.LengthSquared() < 1e-10f)
        {
            z = Vector3.UnitZ;
        }

        z = Vector3.Normalize(z);
        Vector3 y = up;
        if (MathF.Abs(Vector3.Dot(y, z)) > 0.999f)
        {
            y = MathF.Abs(z.Y) > 0.9f ? Vector3.UnitZ : Vector3.UnitY;
        }

        Vector3 x = Vector3.Normalize(Vector3.Cross(y, z));
        y = Vector3.Cross(z, x);
        Matrix4x4 m = new(
            x.X, y.X, z.X, 0f,
            x.Y, y.Y, z.Y, 0f,
            x.Z, y.Z, z.Z, 0f,
            0f, 0f, 0f, 1f);
        return Quaternion.CreateFromRotationMatrix(m);
    }
}

/// <summary>What a part does for a vehicle.</summary>
public enum VehiclePartKind
{
    /// <summary>A chassis plate. The first plate of a vehicle is its root; only plates can be one.</summary>
    Plate = 0,
    Wheel = 1,
    Motor = 2,
    Seat = 3,
    Booster = 4,
    /// <summary>Anything glued on for weight or looks. It adds mass and a collider and nothing else.</summary>
    Payload = 5,
    /// <summary>Pushes the construct from its mount, away from the mount's face, while it has charge. Works in space and air.</summary>
    Thruster = 6,
    /// <summary>A sealed room. It keeps breathing things alive while every one of its openings is closed.</summary>
    LifeCapsule = 7,
    /// <summary>A door that plugs an opening of a life capsule. Shut, it seals the capsule; open, it lets air out.</summary>
    Hatch = 8,
}

/// <summary>The primitive a part is drawn and collided as.</summary>
public enum VehiclePartShape
{
    /// <summary>A box of the part's Size, standing on its origin.</summary>
    Box = 0,
    /// <summary>A cylinder whose axle is the part's local X. Size.X is its width, Size.Y its diameter.</summary>
    CylinderX = 1,
}

/// <summary>
/// Socket types. The first group are host sockets on a part; the second group are Root sockets, one per
/// part. A host socket lists the Root types it accepts.
/// </summary>
public enum VehicleSocketType
{
    /// <summary>A glue face on a plate. Accepts PlateBase and PayloadBase.</summary>
    Plate = 0,
    WheelMount = 1,
    MotorMount = 2,
    SeatMount = 3,
    BoostMount = 4,
    ThrusterMount = 5,

    PlateBase = 10,
    WheelBase = 11,
    MotorBase = 12,
    SeatBase = 13,
    BoostBase = 14,
    PayloadBase = 15,
    ThrusterBase = 16,
}

/// <summary>The six directions of a frame: +Y, -Y, +Z, -Z, +X (left), -X (right).</summary>
public enum VehicleFace
{
    Up,
    Down,
    Forward,
    Back,
    Left,
    Right,
}

/// <summary>An RGB colour, each channel 0..1.</summary>
public readonly record struct VColor(float R, float G, float B)
{
    public static readonly VColor White = new(0.92f, 0.94f, 0.96f);
    public static readonly VColor Aero = new(0.35f, 0.75f, 0.95f);
    public static readonly VColor Dark = new(0.13f, 0.15f, 0.18f);
    public static readonly VColor Amber = new(0.98f, 0.72f, 0.20f);
    public static readonly VColor Green = new(0.35f, 0.85f, 0.50f);
    public static readonly VColor Lilac = new(0.70f, 0.62f, 0.95f);
}

/// <summary>A named attachment point of a part, in the part's local space.</summary>
public sealed class VehicleSocketDef
{
    public string Name { get; }
    public VehicleSocketType Type { get; }
    public Vector3 LocalPosition { get; }
    public Quaternion LocalRotation { get; }
    public VehicleSocketType[] Accepts { get; }

    public VehicleSocketDef(
        string name,
        VehicleSocketType type,
        Vector3 localPosition,
        Quaternion localRotation,
        params VehicleSocketType[] accepts)
    {
        Name = name;
        Type = type;
        LocalPosition = localPosition;
        LocalRotation = localRotation;
        Accepts = accepts ?? Array.Empty<VehicleSocketType>();
    }

    /// <summary>A socket at <paramref name="localPosition"/> whose -Z points along <paramref name="face"/> and whose +Y is <paramref name="up"/>.</summary>
    public static VehicleSocketDef OnFace(
        string name,
        VehicleSocketType type,
        Vector3 localPosition,
        VehicleFace face,
        VehicleFace up,
        params VehicleSocketType[] accepts)
    {
        return new VehicleSocketDef(
            name, type, localPosition,
            VehicleFrame.FaceRotation(VehicleFrame.Direction(face), VehicleFrame.Direction(up)),
            accepts);
    }

    public bool AcceptsType(VehicleSocketType other) => Array.IndexOf(Accepts, other) >= 0;
}

/// <summary>One kind of part a vehicle can be built from.</summary>
public sealed class VehiclePartDef
{
    public string Id { get; }
    public string DisplayName { get; }
    public VehiclePartKind Kind { get; }
    public VehiclePartShape Shape { get; }

    /// <summary>Full size in metres: X width, Y height (a wheel's diameter), Z length.</summary>
    public Vector3 Size { get; }
    public float MassKg { get; }
    public VColor Color { get; }

    /// <summary>Where the part attaches to a host. Every part has exactly one.</summary>
    public VehicleSocketDef Root { get; }

    /// <summary>Points on this part that other parts can attach to. May be empty.</summary>
    public VehicleSocketDef[] Sockets { get; }

    /// <summary>Tire friction of a wheel. 0 for anything else.</summary>
    public float WheelGrip { get; }

    /// <summary>Drive force a motor gives the vehicle, in newtons. 0 for anything else.</summary>
    public float EngineForce { get; }

    /// <summary>The top speed a motor allows the vehicle, in metres per second. 0 for anything else.</summary>
    public float TopSpeed { get; }

    /// <summary>Push a booster gives along the vehicle's forward, in newtons. 0 for anything else.</summary>
    public float BoostForce { get; }

    /// <summary>
    /// Push a thruster gives at full charge and full command, in newtons, along the direction away from its mount's face.
    /// 0 for anything else.
    /// </summary>
    public float ThrustForce { get; }

    public VehiclePartDef(
        string id,
        string displayName,
        VehiclePartKind kind,
        VehiclePartShape shape,
        Vector3 size,
        float massKg,
        VColor color,
        VehicleSocketDef root,
        VehicleSocketDef[] sockets,
        float wheelGrip = 0f,
        float engineForce = 0f,
        float topSpeed = 0f,
        float boostForce = 0f,
        float thrustForce = 0f)
    {
        Id = id;
        DisplayName = displayName;
        Kind = kind;
        Shape = shape;
        Size = size;
        MassKg = massKg;
        Color = color;
        Root = root;
        Sockets = sockets ?? Array.Empty<VehicleSocketDef>();
        WheelGrip = wheelGrip;
        EngineForce = engineForce;
        TopSpeed = topSpeed;
        BoostForce = boostForce;
        ThrustForce = thrustForce;
    }

    public bool IsWheel => Kind == VehiclePartKind.Wheel;
    public float WheelRadius => Size.Y * 0.5f;
    public float WheelWidth => Size.X;

    public VehicleSocketDef? FindSocket(string name)
    {
        for (int i = 0; i < Sockets.Length; i++)
        {
            if (string.Equals(Sockets[i].Name, name, StringComparison.Ordinal))
            {
                return Sockets[i];
            }
        }

        return null;
    }
}

/// <summary>One part attached to a vehicle, placed in the vehicle frame.</summary>
public sealed class VehicleAttachment
{
    public VehiclePartDef Def { get; }
    public VehicleAttachment? Parent { get; }

    /// <summary>The name of the parent's socket this part occupies. Empty for the root plate.</summary>
    public string HostSocketName { get; }

    /// <summary>The part's origin in the vehicle frame.</summary>
    public Vector3 Position { get; }

    /// <summary>The part's rotation in the vehicle frame.</summary>
    public Quaternion Rotation { get; }

    public VehicleAttachment(
        VehiclePartDef def,
        VehicleAttachment? parent,
        string hostSocketName,
        Vector3 position,
        Quaternion rotation)
    {
        Def = def;
        Parent = parent;
        HostSocketName = hostSocketName ?? string.Empty;
        Position = position;
        Rotation = rotation;
    }

    public bool IsRoot => Parent == null;
    public bool IsWheel => Def.IsWheel;

    public Vector3 GetSocketPosition(VehicleSocketDef socket) =>
        Position + Vector3.Transform(socket.LocalPosition, Rotation);

    public Quaternion GetSocketRotation(VehicleSocketDef socket) => Rotation * socket.LocalRotation;

    public VehicleSocketDef? FindSocket(string name) => Def.FindSocket(name);
}

/// <summary>Where a held part would go if it were attached now.</summary>
public readonly record struct VehicleSnap(
    VehicleAttachment Host,
    VehicleSocketDef Socket,
    Vector3 Position,
    Quaternion Rotation,
    float Distance);

/// <summary>What the parts of a vehicle add up to.</summary>
public readonly record struct VehicleStats
{
    public float MassKg { get; init; }
    public Vector3 CenterOfMass { get; init; }
    public float EngineForce { get; init; }
    public float TopSpeed { get; init; }
    public float BoostForce { get; init; }
    public int PartCount { get; init; }
    public int WheelCount { get; init; }
    public int SteeringWheelCount { get; init; }
    public int DrivenWheelCount { get; init; }
    public int SeatCount { get; init; }

    /// <summary>How many thrusters the construct has.</summary>
    public int ThrusterCount { get; init; }

    /// <summary>The sum of the thrust of every thruster at full charge, in newtons.</summary>
    public float TotalThrust { get; init; }

    /// <summary>How many life capsules the construct has.</summary>
    public int CapsuleCount { get; init; }

    /// <summary>Distance from the foremost to the rearmost axle, in metres. 0 with fewer than two axles.</summary>
    public float Wheelbase { get; init; }

    /// <summary>Mean distance between the left and the right wheel of an axle, in metres.</summary>
    public float Track { get; init; }

    /// <summary>Mean tire friction over the wheels. 0 with no wheels.</summary>
    public float Grip { get; init; }

    /// <summary>True when the vehicle has a motor and at least two wheels on two different axles.</summary>
    public bool IsDrivable { get; init; }

    public static VehicleStats Empty { get; } = new();
}

/// <summary>A float that follows a target on a damped spring. The project's convention for anything that changes smoothly.</summary>
public struct VehicleSpring
{
    public float Value;
    public float Velocity;
    public readonly float FrequencyHz;
    public readonly float DampingRatio;

    public VehicleSpring(float frequencyHz, float dampingRatio, float initial = 0f)
    {
        FrequencyHz = MathF.Max(0.1f, frequencyHz);
        DampingRatio = dampingRatio;
        Value = initial;
        Velocity = 0f;
    }

    /// <summary>Advances the spring towards <paramref name="target"/> and returns its value. dt is clamped to 1/30 s.</summary>
    public float Step(float target, float dt)
    {
        float h = Math.Clamp(dt, 0f, 1f / 30f);
        if (h <= 0f)
        {
            return Value;
        }

        float omega = MathF.Tau * FrequencyHz;
        float acceleration = omega * omega * (target - Value) - 2f * DampingRatio * omega * Velocity;
        Velocity += acceleration * h;
        Value += Velocity * h;
        return Value;
    }

    public void SnapTo(float value)
    {
        Value = value;
        Velocity = 0f;
    }
}

/// <summary>Small helpers shared by the assembly and the node code.</summary>
public static class VehicleMath
{
    /// <summary>The distance from a point to a ray, and how far along the ray that closest point is.</summary>
    public static float DistanceToRay(Vector3 point, Vector3 origin, Vector3 direction, out float along)
    {
        Vector3 toPoint = point - origin;
        along = Vector3.Dot(toPoint, direction);
        Vector3 closest = along > 0f ? origin + direction * along : origin;
        return Vector3.Distance(point, closest);
    }

    /// <summary>The angle between two directions, in degrees. 0 when either is too short to be a direction.</summary>
    public static float AngleDegrees(Vector3 a, Vector3 b)
    {
        float lengths = a.Length() * b.Length();
        if (lengths < 1e-8f)
        {
            return 0f;
        }

        float cosine = Vector3.Dot(a, b) / lengths;
        return MathF.Acos(Math.Clamp(cosine, -1f, 1f)) * (180f / MathF.PI);
    }
}
