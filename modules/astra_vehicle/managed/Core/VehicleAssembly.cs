#nullable enable

using System;
using System.Collections.Generic;
using System.Numerics;

namespace Astra.Vehicles;

/// <summary>
/// The graph of parts of one vehicle: a root plate plus everything attached to it, in the
/// vehicle frame (the root plate's frame). Mutations raise <see cref="Changed"/> exactly once.
/// </summary>
public sealed class VehicleAssembly
{
    private readonly List<VehicleAttachment> _attachments = new();
    private VehicleAttachment? _root;

    /// <summary>The root plate, or null when the assembly is empty.</summary>
    public VehicleAttachment? Root => _root;

    /// <summary>Root first, then the parts in the order they were attached.</summary>
    public IReadOnlyList<VehicleAttachment> Attachments => _attachments;

    public int Count => _attachments.Count;
    public bool IsEmpty => _attachments.Count == 0;

    public event Action? Changed;

    public bool Contains(VehicleAttachment attachment) => _attachments.Contains(attachment);

    /// <summary>Makes <paramref name="plate"/> the root of a new assembly, at the origin, identity rotation.</summary>
    public VehicleAttachment Start(VehiclePartDef plate)
    {
        if (!IsEmpty)
        {
            throw new InvalidOperationException("The assembly already has a root plate.");
        }
        if (plate.Kind != VehiclePartKind.Plate)
        {
            throw new InvalidOperationException($"Part '{plate.Id}' is not a plate and cannot be the root.");
        }
        var root = new VehicleAttachment(plate, null, string.Empty, Vector3.Zero, Quaternion.Identity);
        _root = root;
        _attachments.Add(root);
        RaiseChanged();
        return root;
    }

    /// <summary>True when some attachment in <paramref name="attachments"/> occupies <paramref name="socket"/> on <paramref name="host"/>.</summary>
    public static bool IsSocketOccupied(IReadOnlyList<VehicleAttachment> attachments, VehicleAttachment host, VehicleSocketDef socket)
    {
        foreach (var attachment in attachments)
        {
            if (attachment.Parent == host && attachment.HostSocketName == socket.Name)
            {
                return true;
            }
        }
        return false;
    }

    /// <summary>
    /// The mating rule. A part attached to host socket <paramref name="socket"/> gets the socket's
    /// frame, turned 180 degrees about the socket's up so its Root points back at the host, plus any
    /// extra quarter turns about the socket's normal; <paramref name="quarterTurns"/> counts 90-degree
    /// steps. The part's origin lands so that its Root socket coincides with the host socket.
    /// </summary>
    public static (Vector3 Position, Quaternion Rotation) Mate(VehicleAttachment host, VehicleSocketDef socket, VehiclePartDef part, int quarterTurns)
    {
        // The formula and its convention note live in VehicleMating, shared with the ECS world.
        return VehicleMating.Mate(host.Position, host.Rotation, socket, part, quarterTurns);
    }

    /// <summary>
    /// Attaches <paramref name="part"/> to <paramref name="host"'s socket <paramref name="socketName"/>.
    /// On failure nothing changes and <paramref name="reason"/> says why.
    /// </summary>
    public bool TryAttach(VehiclePartDef part, VehicleAttachment host, string socketName, int quarterTurns, out VehicleAttachment? attachment, out string reason)
    {
        attachment = null;
        if (!Contains(host))
        {
            reason = "host is not in this assembly";
            return false;
        }
        var socket = host.FindSocket(socketName);
        if (socket is null)
        {
            reason = $"no socket named {socketName} on {host.Def.DisplayName}";
            return false;
        }
        if (IsSocketOccupied(_attachments, host, socket))
        {
            reason = $"socket {socketName} is occupied";
            return false;
        }
        if (!socket.AcceptsType(part.Root.Type))
        {
            reason = $"socket {socketName} does not accept {part.Root.Type}";
            return false;
        }

        var (position, rotation) = Mate(host, socket, part, quarterTurns);
        var newAttachment = new VehicleAttachment(part, host, socketName, position, rotation);
        _attachments.Add(newAttachment);
        attachment = newAttachment;
        reason = string.Empty;
        RaiseChanged();
        return true;
    }

    /// <summary>
    /// Removes <paramref name="attachment"/> and every part that is only connected to the root
    /// through it (a walk from the root over Parent links; whatever is not reached goes). Removing
    /// the root removes everything. Returns how many attachments were removed.
    /// </summary>
    public int Detach(VehicleAttachment attachment)
    {
        if (!Contains(attachment))
        {
            return 0;
        }

        // Everything reachable from the root without going through `attachment` stays.
        var keep = new HashSet<VehicleAttachment>();
        var stack = new Stack<VehicleAttachment>();
        if (_root is not null)
        {
            stack.Push(_root);
        }
        while (stack.Count > 0)
        {
            var current = stack.Pop();
            if (ReferenceEquals(current, attachment))
            {
                continue;
            }
            keep.Add(current);
            foreach (var candidate in _attachments)
            {
                if (ReferenceEquals(candidate.Parent, current))
                {
                    stack.Push(candidate);
                }
            }
        }

        int removed = 0;
        for (int i = _attachments.Count - 1; i >= 0; i--)
        {
            if (!keep.Contains(_attachments[i]))
            {
                _attachments.RemoveAt(i);
                removed++;
            }
        }
        if (ReferenceEquals(_root, attachment))
        {
            _root = null;
        }
        if (removed > 0)
        {
            RaiseChanged();
        }
        return removed;
    }

    /// <summary>
    /// Makes this assembly a copy of <paramref name="source"/>: the same parts on the same sockets,
    /// each at its source position and rotation, so quarter turns carry over. The source is checked
    /// and copied before this assembly changes, so a malformed source leaves this assembly as it was.
    /// Copying an assembly onto itself changes nothing. Raises <see cref="Changed"/> once.
    /// </summary>
    public void CopyFrom(VehicleAssembly source)
    {
        ArgumentNullException.ThrowIfNull(source);
        if (ReferenceEquals(source, this))
        {
            return;
        }

        if (source.Root is not { } sourceRoot)
        {
            Clear();
            return;
        }

        var root = new VehicleAttachment(sourceRoot.Def, null, string.Empty, sourceRoot.Position, sourceRoot.Rotation);
        var copies = new List<VehicleAttachment>(source.Count) { root };
        var map = new Dictionary<VehicleAttachment, VehicleAttachment> { [sourceRoot] = root };
        foreach (VehicleAttachment part in source.Attachments)
        {
            if (ReferenceEquals(part, sourceRoot))
            {
                continue;
            }

            if (part.Parent is null || !map.TryGetValue(part.Parent, out VehicleAttachment? host))
            {
                throw new InvalidOperationException(
                    $"Part '{part.Def.Id}' is not attached to a part before it in the source.");
            }

            if (host.FindSocket(part.HostSocketName) is null)
            {
                throw new InvalidOperationException(
                    $"Part '{part.Def.Id}' names socket '{part.HostSocketName}', which its host does not have.");
            }

            var copy = new VehicleAttachment(part.Def, host, part.HostSocketName, part.Position, part.Rotation);
            copies.Add(copy);
            map[part] = copy;
        }

        // Nothing above has changed this assembly, so a failed check leaves it intact.
        _attachments.Clear();
        _attachments.AddRange(copies);
        _root = root;
        RaiseChanged();
    }

    /// <summary>Removes every attachment, including the root.</summary>
    public void Clear()
    {
        if (IsEmpty)
        {
            return;
        }
        _attachments.Clear();
        _root = null;
        RaiseChanged();
    }

    /// <summary>
    /// The nearest free socket to the aim ray: among the sockets of every attachment that accept
    /// <paramref name="held"'s Root type and are free, the ones within <paramref name="snapRadius"/>
    /// of the ray line and no farther than <paramref name="maxDistance"/> along it, nearest along
    /// the ray first. Returns the mated transform (quarterTurns 0) of that socket, or null.
    /// </summary>
    public VehicleSnap? FindSnap(VehiclePartDef held, Vector3 rayOrigin, Vector3 rayDirection, float maxDistance = 6f, float snapRadius = 1f)
    {
        if (rayDirection.LengthSquared() < 1e-12f)
        {
            return null;
        }
        Vector3 direction = Vector3.Normalize(rayDirection);

        VehicleSnap? best = null;
        float bestAlong = float.MaxValue;
        foreach (var host in _attachments)
        {
            foreach (var socket in host.Def.Sockets)
            {
                if (!socket.AcceptsType(held.Root.Type))
                {
                    continue;
                }
                if (IsSocketOccupied(_attachments, host, socket))
                {
                    continue;
                }
                Vector3 socketPosition = host.GetSocketPosition(socket);
                float distanceToRay = VehicleMath.DistanceToRay(socketPosition, rayOrigin, direction, out float along);
                if (along < 0f || along > maxDistance || distanceToRay > snapRadius)
                {
                    continue;
                }
                if (along < bestAlong)
                {
                    bestAlong = along;
                    var (position, rotation) = Mate(host, socket, held, 0);
                    best = new VehicleSnap(host, socket, position, rotation, along);
                }
            }
        }
        return best;
    }

    private void RaiseChanged()
    {
        Changed?.Invoke();
    }
}
