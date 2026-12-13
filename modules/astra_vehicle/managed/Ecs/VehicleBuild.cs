#nullable enable

using System.Collections.Generic;
using System.Numerics;
using Arch.Core;

namespace Astra.Vehicles.Ecs;

// The vehicle parts as Astra ECS data. A part is an entity with the components below; a construct
// (parts stuck together, moving as one body) is an entity with ConstructInfo. There is no vehicle
// object: a car is whatever construct has a motor, a seat and wheels on two axles. The rules are in
// Documentation/VehicleBuilder_Plan_2026-12-12.md ("ECS layout").
//
// The frame of a construct is not stored here: the Godot body of a construct holds it, and every
// pose of its parts is in that frame. Detaching keeps the frame, so the parts of a split stay where
// they were.

/// <summary>The catalog definition of a part.</summary>
public struct PartDefComponent
{
    public VehiclePartDef Def;
}

/// <summary>A part's pose in the frame of its construct.</summary>
public struct PosePart
{
    public Vector3 Position;
    public Quaternion Rotation;
}

/// <summary>The construct a part belongs to. Every part has one.</summary>
public struct ConstructMember
{
    public int ConstructId;
}

/// <summary>
/// The host part a part is stuck to, and the name of the host's socket it sits on. A construct's base
/// has none; every other part of a construct has exactly one.
/// </summary>
public struct AttachedTo
{
    public Entity Host;
    public string Socket;
}

/// <summary>
/// A construct: parts stuck together. <see cref="Stats"/> is recomputed when <see cref="Dirty"/> is set;
/// <see cref="Revision"/> changes whenever the set of parts or their links changes, so a body knows
/// when to rebuild its children.
/// </summary>
public struct ConstructInfo
{
    public int Id;
    public VehicleStats Stats;
    public bool Dirty;
    public int Revision;
}

/// <summary>
/// The state of a hatch. A hatch that is open lets air out of the capsule it plugs and lets people through. Only
/// hatch parts carry it. A hatch starts shut.
/// </summary>
public struct HatchState
{
    public bool Open;
}

/// <summary>
/// Where a held part would go: a free socket of a part of a construct, hit by the aim line. The
/// position and rotation are the held part's pose in that construct's frame; <see cref="Lateral"/> is
/// the socket's distance from the aim line and <see cref="Along"/> its distance along it.
/// </summary>
public readonly record struct SocketHit(
    Entity Host,
    VehicleSocketDef Socket,
    Vector3 Position,
    Quaternion Rotation,
    float Along,
    float Lateral);

/// <summary>
/// A part as a construct holds it: its entity, definition, pose in the construct frame, and the name of
/// the socket of its host it sits on (null for a base).
/// </summary>
public readonly record struct PartView(Entity Part, VehiclePartDef Def, Vector3 Position, Quaternion Rotation, bool IsBase, string? HostSocket)
{
    public bool IsWheel => Def.IsWheel;
}

/// <summary>
/// The systems of the vehicle parts, as static functions over a world. They change the world only
/// through these functions, so every rule is in one place and can be checked without the engine.
/// </summary>
public static class VehicleBuild
{
    /// <summary>Two sockets whose distance to the aim line differs by less than this are equally close, and the nearer along the ray wins.</summary>
    public const float SnapTie = 0.005f;

    private static readonly QueryDescription MemberQuery = new QueryDescription().WithAll<ConstructMember>();
    private static readonly QueryDescription AttachedQuery = new QueryDescription().WithAll<AttachedTo>();
    private static readonly QueryDescription ConstructQuery = new QueryDescription().WithAll<ConstructInfo>();

    /// <summary>A loose part: a new construct of one part, its pose <paramref name="rotation"/> in the construct frame.</summary>
    public static Entity SpawnPart(World world, VehiclePartDef def, Vector3 position, Quaternion rotation)
    {
        int id = NextConstructId(world);
        world.Create(new ConstructInfo { Id = id, Dirty = true, Revision = 1 });
        Entity part = world.Create(
            new PartDefComponent { Def = def },
            new PosePart { Position = position, Rotation = rotation },
            new ConstructMember { ConstructId = id });

        // A thruster starts empty and a hatch starts shut.
        if (def.Kind == VehiclePartKind.Thruster)
        {
            world.Add(part, new ThrusterCharge());
        }
        if (def.Kind == VehiclePartKind.Hatch)
        {
            world.Add(part, new HatchState());
        }

        return part;
    }

    /// <summary>
    /// The part stuck to <paramref name="socketName"/> of <paramref name="host"/>, or null when that socket is free.
    /// </summary>
    public static Entity? OccupantOf(World world, Entity host, string socketName)
    {
        Entity? occupant = null;
        world.Query(AttachedQuery, (Entity entity, ref AttachedTo link) =>
        {
            if (link.Host == host && link.Socket == socketName)
            {
                occupant = entity;
            }
        });
        return occupant;
    }

    /// <summary>Opens or shuts a hatch. A part without a hatch state gets one first.</summary>
    public static void SetHatchOpen(World world, Entity hatch, bool open)
    {
        var state = new HatchState { Open = open };
        if (world.Has<HatchState>(hatch))
        {
            world.Set(hatch, state);
        }
        else
        {
            world.Add(hatch, state);
        }
    }

    /// <summary>True when the hatch is open. A part without a hatch state is shut.</summary>
    public static bool IsHatchOpen(World world, Entity hatch) =>
        world.Has<HatchState>(hatch) && world.Get<HatchState>(hatch).Open;

    /// <summary>
    /// Sticks the base of a construct to a free socket of a part of another construct. The whole
    /// construct moves rigidly: its base lands on the socket and its parts keep their places relative
    /// to the base. A part that is stuck to something cannot be attached; take it off first. On failure
    /// nothing changes and <paramref name="reason"/> says why.
    /// </summary>
    public static bool TryAttach(World world, Entity part, Entity host, string socketName, int quarterTurns, out string reason)
    {
        if (!world.IsAlive(part) || !world.IsAlive(host))
        {
            reason = "a part is gone";
            return false;
        }

        if (part == host)
        {
            reason = "a part cannot be stuck to itself";
            return false;
        }

        if (world.Has<AttachedTo>(part))
        {
            reason = "the part is stuck to something; take it off first";
            return false;
        }

        int movingId = ConstructOf(world, part);
        int hostId = ConstructOf(world, host);
        if (movingId == hostId)
        {
            reason = "that would stick a construct to itself";
            return false;
        }

        VehiclePartDef hostDef = world.Get<PartDefComponent>(host).Def;
        VehiclePartDef partDef = world.Get<PartDefComponent>(part).Def;
        VehicleSocketDef? socket = hostDef.FindSocket(socketName);
        if (socket is null)
        {
            reason = $"no socket named {socketName} on {hostDef.DisplayName}";
            return false;
        }

        if (IsSocketOccupied(world, host, socketName))
        {
            reason = $"socket {socketName} is occupied";
            return false;
        }

        if (!socket.AcceptsType(partDef.Root.Type))
        {
            reason = $"socket {socketName} does not accept {partDef.Root.Type}";
            return false;
        }

        PosePart hostPose = world.Get<PosePart>(host);
        PosePart basePose = world.Get<PosePart>(part);
        var (targetPosition, targetRotation) =
            VehicleMating.Mate(hostPose.Position, hostPose.Rotation, socket, partDef, quarterTurns);

        // The change of pose that takes the base from where it is to the socket. Applied to every
        // part of the moving construct, it keeps their places relative to the base.
        Quaternion change = targetRotation * Quaternion.Inverse(basePose.Rotation);
        foreach (Entity member in PartsOf(world, movingId))
        {
            PosePart pose = world.Get<PosePart>(member);
            world.Set(member, new PosePart
            {
                Position = targetPosition + Vector3.Transform(pose.Position - basePose.Position, change),
                Rotation = Quaternion.Normalize(change * pose.Rotation),
            });
            world.Set(member, new ConstructMember { ConstructId = hostId });
        }

        world.Add(part, new AttachedTo { Host = host, Socket = socketName });
        DestroyConstruct(world, movingId);
        MarkChanged(world, hostId);
        reason = string.Empty;
        return true;
    }

    /// <summary>
    /// Takes a part off the part it is stuck to. The part and everything stuck to it, all the way down,
    /// become a new construct that keeps its place; the rest of the construct stays. A base cannot be
    /// taken off. Nothing is destroyed. <paramref name="detached"/> is the new construct.
    /// The new construct's frame is the taken part's own origin, as a freshly spawned part's is: the
    /// poses of the moved parts are re-expressed from that origin, so a body placed at the part's world
    /// transform sits on the part itself, not on the construct it came from.
    /// </summary>
    public static bool TryDetach(World world, Entity part, out Entity detached, out string reason)
    {
        detached = default;
        if (!world.IsAlive(part))
        {
            reason = "the part is gone";
            return false;
        }

        if (!world.Has<AttachedTo>(part))
        {
            reason = "that part is a base; only a part stuck to something can be taken off";
            return false;
        }

        int oldId = ConstructOf(world, part);
        var subtree = new List<Entity> { part };
        for (int i = 0; i < subtree.Count; i++)
        {
            subtree.AddRange(ChildrenOf(world, subtree[i]));
        }

        world.Remove<AttachedTo>(part);
        int newId = NextConstructId(world);
        detached = world.Create(new ConstructInfo { Id = newId, Dirty = true, Revision = 1 });

        // The new frame is the taken part's own origin. Every moved part keeps its place in the world, but its
        // pose is now measured from that origin, so the taken part itself becomes the identity pose.
        PosePart taken = world.Get<PosePart>(part);
        Quaternion back = Quaternion.Inverse(taken.Rotation);
        foreach (Entity moved in subtree)
        {
            PosePart pose = world.Get<PosePart>(moved);
            world.Set(moved, new PosePart
            {
                Position = Vector3.Transform(pose.Position - taken.Position, back),
                Rotation = Quaternion.Normalize(back * pose.Rotation),
            });
            world.Set(moved, new ConstructMember { ConstructId = newId });
        }

        MarkChanged(world, oldId);
        reason = string.Empty;
        return true;
    }

    /// <summary>
    /// Removes a construct of exactly one part from the world and returns that part's definition, for a
    /// hand that takes it. False when the construct has more than one part or does not exist.
    /// </summary>
    public static bool TakeLoose(World world, int constructId, out VehiclePartDef def)
    {
        def = null!;
        List<Entity> members = PartsOf(world, constructId);
        if (members.Count != 1)
        {
            return false;
        }

        def = world.Get<PartDefComponent>(members[0]).Def;
        world.Destroy(members[0]);
        DestroyConstruct(world, constructId);
        return true;
    }

    /// <summary>
    /// The nearest free socket of a construct that the aim line passes closest to, where a part of
    /// <paramref name="held"/> would go, with the held part turned by <paramref name="quarterTurns"/>.
    /// The ray is in the construct's frame. Only sockets within <paramref name="snapRadius"/> of the line
    /// and within <paramref name="reach"/> along it count; among equally close ones the nearer along wins.
    /// </summary>
    public static SocketHit? FindSnapInConstruct(
        World world,
        int constructId,
        VehiclePartDef held,
        Vector3 rayOrigin,
        Vector3 rayDirection,
        float reach,
        float snapRadius,
        int quarterTurns)
    {
        if (rayDirection.LengthSquared() < 1e-12f)
        {
            return null;
        }

        Vector3 direction = Vector3.Normalize(rayDirection);
        SocketHit? best = null;
        foreach (PartView host in ViewOf(world, constructId))
        {
            foreach (VehicleSocketDef socket in host.Def.Sockets)
            {
                if (!socket.AcceptsType(held.Root.Type) || IsSocketOccupied(world, host.Part, socket.Name))
                {
                    continue;
                }

                Vector3 socketPosition = host.Position + Vector3.Transform(socket.LocalPosition, host.Rotation);
                float lateral = VehicleMath.DistanceToRay(socketPosition, rayOrigin, direction, out float along);
                if (along < 0f || along > reach || lateral > snapRadius)
                {
                    continue;
                }

                if (best is { } current && !IsCloser(lateral, along, current.Lateral, current.Along))
                {
                    continue;
                }

                var (position, rotation) = VehicleMating.Mate(host.Position, host.Rotation, socket, held, quarterTurns);
                best = new SocketHit(host.Part, socket, position, rotation, along, lateral);
            }
        }

        return best;
    }

    /// <summary>
    /// The nearest free socket of any construct except <paramref name="excludedConstruct"/>, for a ray in
    /// one frame shared by all parts. Used by the checks, where every construct sits in the same frame.
    /// </summary>
    public static SocketHit? FindSnap(
        World world,
        VehiclePartDef held,
        Vector3 rayOrigin,
        Vector3 rayDirection,
        float maxDistance = 6f,
        float snapRadius = 1f,
        int excludedConstruct = -1)
    {
        SocketHit? best = null;
        foreach (int id in ConstructIds(world))
        {
            if (id == excludedConstruct)
            {
                continue;
            }

            SocketHit? hit = FindSnapInConstruct(world, id, held, rayOrigin, rayDirection, maxDistance, snapRadius, 0);
            if (hit is { } found && (best is not { } current || IsCloser(found.Lateral, found.Along, current.Lateral, current.Along)))
            {
                best = found;
            }
        }

        return best;
    }

    /// <summary>
    /// True when a socket at <paramref name="lateral"/> from the aim line and <paramref name="along"/> it is a
    /// better snap than the best so far: clearly closer to the line, or equally close and nearer along it.
    /// </summary>
    public static bool IsCloser(float lateral, float along, float bestLateral, float bestAlong)
    {
        if (lateral < bestLateral - SnapTie)
        {
            return true;
        }

        return MathF.Abs(lateral - bestLateral) <= SnapTie && along < bestAlong;
    }

    /// <summary>Recomputes the stats of every construct whose parts changed. Returns how many were recomputed.</summary>
    public static int RecomputeDirtyStats(World world)
    {
        var dirty = new List<int>();
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Dirty)
            {
                dirty.Add(info.Id);
            }
        });

        foreach (int id in dirty)
        {
            var placements = new List<PartPlacement>();
            foreach (PartView view in ViewOf(world, id))
            {
                placements.Add(new PartPlacement(view.Def, view.Position, view.Rotation));
            }

            VehicleStats stats = placements.Count > 0 ? VehicleStatsCalculator.Compute(placements) : VehicleStats.Empty;
            world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
            {
                if (info.Id == id)
                {
                    info.Stats = stats;
                    info.Dirty = false;
                }
            });
        }

        return dirty.Count;
    }

    /// <summary>The stats of a construct as last recomputed. Call <see cref="RecomputeDirtyStats"/> first.</summary>
    public static VehicleStats StatsOf(World world, int constructId)
    {
        VehicleStats stats = VehicleStats.Empty;
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id == constructId)
            {
                stats = info.Stats;
            }
        });
        return stats;
    }

    /// <summary>The revision of a construct: it changes whenever its parts or their links change.</summary>
    public static int RevisionOf(World world, int constructId)
    {
        int revision = 0;
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id == constructId)
            {
                revision = info.Revision;
            }
        });
        return revision;
    }

    /// <summary>The id of a construct entity.</summary>
    public static int IdOfConstruct(World world, Entity construct) => world.Get<ConstructInfo>(construct).Id;

    /// <summary>The construct entity with the given id, or null when there is none.</summary>
    public static Entity? ConstructEntityOf(World world, int constructId)
    {
        Entity? found = null;
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id == constructId)
            {
                found = entity;
            }
        });
        return found;
    }

    /// <summary>The construct of a part.</summary>
    public static int ConstructOf(World world, Entity part) => world.Get<ConstructMember>(part).ConstructId;

    /// <summary>The ids of every construct in the world.</summary>
    public static List<int> ConstructIds(World world)
    {
        var ids = new List<int>();
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) => ids.Add(info.Id));
        return ids;
    }

    /// <summary>The number of constructs in the world.</summary>
    public static int ConstructCount(World world)
    {
        int count = 0;
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) => count++);
        return count;
    }

    /// <summary>The parts of a construct.</summary>
    public static List<Entity> PartsOf(World world, int constructId)
    {
        var parts = new List<Entity>();
        world.Query(MemberQuery, (Entity entity, ref ConstructMember member) =>
        {
            if (member.ConstructId == constructId)
            {
                parts.Add(entity);
            }
        });
        return parts;
    }

    /// <summary>The parts of a construct with their poses in its frame; the base is the part with no link.</summary>
    public static List<PartView> ViewOf(World world, int constructId)
    {
        var views = new List<PartView>();
        foreach (Entity part in PartsOf(world, constructId))
        {
            PosePart pose = world.Get<PosePart>(part);
            bool isBase = !world.Has<AttachedTo>(part);
            string? hostSocket = isBase ? null : world.Get<AttachedTo>(part).Socket;
            views.Add(new PartView(
                part,
                world.Get<PartDefComponent>(part).Def,
                pose.Position,
                pose.Rotation,
                isBase,
                hostSocket));
        }

        return views;
    }

    /// <summary>True when a part is stuck to another part on that socket.</summary>
    public static bool IsSocketOccupied(World world, Entity host, string socketName)
    {
        bool occupied = false;
        world.Query(AttachedQuery, (Entity entity, ref AttachedTo link) =>
        {
            if (link.Host == host && link.Socket == socketName)
            {
                occupied = true;
            }
        });
        return occupied;
    }

    private static List<Entity> ChildrenOf(World world, Entity host)
    {
        var children = new List<Entity>();
        world.Query(AttachedQuery, (Entity entity, ref AttachedTo link) =>
        {
            if (link.Host == host)
            {
                children.Add(entity);
            }
        });
        return children;
    }

    private static int NextConstructId(World world)
    {
        int max = 0;
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id > max)
            {
                max = info.Id;
            }
        });
        return max + 1;
    }

    /// <summary>Marks a construct for a stats recompute and bumps its revision, so its body rebuilds.</summary>
    private static void MarkChanged(World world, int constructId)
    {
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id == constructId)
            {
                info.Dirty = true;
                info.Revision++;
            }
        });
    }

    private static void DestroyConstruct(World world, int constructId)
    {
        var doomed = new List<Entity>();
        world.Query(ConstructQuery, (Entity entity, ref ConstructInfo info) =>
        {
            if (info.Id == constructId)
            {
                doomed.Add(entity);
            }
        });
        foreach (Entity entity in doomed)
        {
            world.Destroy(entity);
        }
    }
}
