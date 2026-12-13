#nullable enable

using System;
using System.Collections.Generic;
using System.Numerics;
using Arch.Core;

namespace Astra.Vehicles.Ecs;

/// <summary>
/// Whether a life capsule is sealed. A capsule's openings are its sockets of the plate type. It is sealed when every
/// opening has a part on it and no hatch on an opening is open. Air is inside a sealed capsule.
/// </summary>
public static class VehicleSeal
{
    /// <summary>True when the capsule is a life capsule, all of its openings are taken, and none of them is an open hatch.</summary>
    public static bool IsSealed(World world, Entity capsule)
    {
        VehiclePartDef def = world.Get<PartDefComponent>(capsule).Def;
        if (def.Kind != VehiclePartKind.LifeCapsule)
        {
            return false;
        }

        foreach (VehicleSocketDef socket in def.Sockets)
        {
            if (socket.Type != VehicleSocketType.Plate)
            {
                continue;
            }

            Entity? occupant = VehicleBuild.OccupantOf(world, capsule, socket.Name);
            if (occupant is not { } part)
            {
                return false;
            }

            if (VehicleBuild.IsHatchOpen(world, part))
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>
    /// True when <paramref name="point"/> (in the construct frame) is inside the capsule's box. The capsule's origin
    /// is the centre of its bottom face, so the box runs from 0 to its height up, and half its width each way.
    /// </summary>
    public static bool Contains(PartView capsule, Vector3 point)
    {
        Vector3 local = Vector3.Transform(point - capsule.Position, Quaternion.Inverse(capsule.Rotation));
        Vector3 size = capsule.Def.Size;
        return MathF.Abs(local.X) <= size.X * 0.5f
            && local.Y >= 0f
            && local.Y <= size.Y
            && MathF.Abs(local.Z) <= size.Z * 0.5f;
    }

    /// <summary>The sealed capsules of a construct that contain <paramref name="point"/> (in the construct frame).</summary>
    public static List<PartView> SealedCapsulesAt(World world, int constructId, Vector3 point)
    {
        var found = new List<PartView>();
        foreach (PartView view in VehicleBuild.ViewOf(world, constructId))
        {
            if (view.Def.Kind == VehiclePartKind.LifeCapsule && Contains(view, point) && IsSealed(world, view.Part))
            {
                found.Add(view);
            }
        }

        return found;
    }
}
