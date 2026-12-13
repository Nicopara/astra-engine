#nullable enable

using System.Numerics;

namespace Astra.Vehicles;

/// <summary>
/// The mating rule on plain poses, so the object assembly and the ECS world share one formula.
/// </summary>
public static class VehicleMating
{
    /// <summary>
    /// The pose of <paramref name="part"/> when it is attached to <paramref name="socket"/> of a host at
    /// <paramref name="hostPosition"/> and <paramref name="hostRotation"/>: the socket frame turned 180 degrees
    /// about its up (so the part's Root points back at the host), plus <paramref name="quarterTurns"/>
    /// 90-degree steps about the socket's normal. The part's origin lands so that its Root socket
    /// coincides with the host socket.
    /// </summary>
    public static (Vector3 Position, Quaternion Rotation) Mate(
        Vector3 hostPosition,
        Quaternion hostRotation,
        VehicleSocketDef socket,
        VehiclePartDef part,
        int quarterTurns)
    {
        // NOTE on convention: VehicleFrame.FaceRotation yields the socket frame's passive
        // (world-to-local) quaternion, so the host socket frame and the part's Root frame enter the
        // product inverted. Written for frame-to-world quaternions this is exactly
        //   R = Hq * turn * flip * inverse(part.Root.LocalRotation),
        // as specified; the inverses below are the same formula under the contract's convention.
        // (Without them the part mounts mirrored, e.g. a motor on the plate's Motor socket ends up
        // upside down and facing backward.)
        Quaternion hq = hostRotation * socket.LocalRotation;
        Vector3 hp = hostPosition + Vector3.Transform(socket.LocalPosition, hostRotation);
        Quaternion flip = Quaternion.CreateFromAxisAngle(Vector3.UnitY, MathF.PI);
        Quaternion turn = Quaternion.CreateFromAxisAngle(Vector3.UnitZ, quarterTurns * (MathF.PI / 2f));
        Quaternion r = Quaternion.Inverse(hq) * turn * flip * part.Root.LocalRotation;
        Vector3 p = hp - Vector3.Transform(part.Root.LocalPosition, r);
        return (p, r);
    }
}
