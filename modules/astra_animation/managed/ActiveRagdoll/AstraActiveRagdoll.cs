using System;
using System.Collections.Generic;
using System.Diagnostics;
using Godot;
using Numerics = System.Numerics;

namespace Astra.Animation;

/// <summary>Three floats with tuple conversion, so ragdoll definitions read as coordinates.</summary>
public readonly record struct AstraRagdollVector3(float X, float Y, float Z)
{
    public static implicit operator AstraRagdollVector3((float X, float Y, float Z) value) => new(value.X, value.Y, value.Z);

    public static implicit operator Numerics.Vector3(AstraRagdollVector3 value) => new(value.X, value.Y, value.Z);
}

/// <summary>
/// One capsule link of a ragdoll and the joint that connects it to its parent. Positions are in
/// character space at the rest pose, with the character facing negative Z. Joint limits are radians
/// for the twist (X), first swing (Y) and second swing (Z) axis; equal bounds lock the axis.
/// </summary>
public sealed record AstraRagdollLink(string Name, int ParentIndex, AstraRagdollVector3 Position, float CapsuleRadius, float CapsuleHeight, float Mass)
{
    /// <summary>Where this link joins its parent, in character space.</summary>
    public AstraRagdollVector3 JointPosition { get; init; } = Position;

    /// <summary>True for a capsule that lies along the forward axis instead of standing upright, as a foot does.</summary>
    public bool CapsuleLiesForward { get; init; }

    public AstraRagdollVector3 LowerLimit { get; init; } = default;

    public AstraRagdollVector3 UpperLimit { get; init; } = default;

    /// <summary>Spring strength of the joint drive at rest, in newton metres per radian.</summary>
    public float Stiffness { get; init; } = 1000f;

    /// <summary>Damping of the joint drive at rest, in newton metres per radian per second.</summary>
    public float Damping { get; init; } = 100f;

    /// <summary>Most torque the joint drive may apply, in newton metres.</summary>
    public float TorqueLimit { get; init; } = 300f;

    /// <summary>
    /// Extra inertia on the joint to the parent, in kg·m². Without it the solver cannot hold a light link under the
    /// whole body: the ankles sag under their drives and the character leans. The root link has no joint.
    /// </summary>
    public float JointArmature { get; init; } = 0.1f;

    public float LinearDamping { get; init; } = 0.05f;

    public float AngularDamping { get; init; } = 1.0f;

    /// <summary>Static and dynamic friction of the link's surface.</summary>
    public float Friction { get; init; } = 0.7f;
}

/// <summary>The links of a ragdoll. Parents come before the links that hang from them, and exactly one link is the root.</summary>
public sealed record AstraRagdollDefinition
{
    public IReadOnlyList<AstraRagdollLink> Links { get; init; } = Array.Empty<AstraRagdollLink>();

    /// <summary>Physics layers every link is on.</summary>
    public uint CollisionLayer { get; init; } = 1;

    /// <summary>Physics layers every link collides with.</summary>
    public uint CollisionMask { get; init; } = 1;
}

/// <summary>
/// A ragdoll made of one physics articulation, driven every physics tick: the links are read,
/// the actuation pass turns the joint commands into drives and brake torques, and the next
/// reading hands the drives to the solver.
/// </summary>
public sealed partial class AstraActiveRagdoll : Node
{
    private AstraRagdollDefinition _definition = null!;
    private int _articulation;
    private bool _failed;
    private int _driveCount;

    private int[] _linkHandles = Array.Empty<int>();
    private int[] _jointIds = Array.Empty<int>();
    private int[] _jointChildren = Array.Empty<int>();
    private int[] _jointParents = Array.Empty<int>();
    private AstraRagdollJoint[] _joints = Array.Empty<AstraRagdollJoint>();
    private AstraRagdollJointCommand[] _commands = Array.Empty<AstraRagdollJointCommand>();
    private AstraRagdollJointState[] _jointStates = Array.Empty<AstraRagdollJointState>();
    private AstraRagdollDrive[] _drives = Array.Empty<AstraRagdollDrive>();
    private AstraJointDriveCommand[] _driveCommands = Array.Empty<AstraJointDriveCommand>();
    private float[] _brakeTorque = Array.Empty<float>();
    private AstraLinkState[] _linkStates = Array.Empty<AstraLinkState>();

    /// <summary>Steps the ragdoll in <see cref="_PhysicsProcess"/>. Clear it to step it by hand.</summary>
    public bool AutoTick { get; set; } = true;

    /// <summary>
    /// Balance support for a standing character: holds the pelvis near its rest height and turns the
    /// torso upright. Clear it when the character is airborne or fully ragdolled.
    /// </summary>
    public bool BalanceEnabled { get; set; } = true;

    /// <summary>How hard the balance pass holds the character up. <see cref="AstraRagdollBalance.RestHeight"/> is filled in from the spawn pose.</summary>
    public AstraRagdollBalance Balance { get; set; } = AstraRagdollBalance.Standing;

    /// <summary>Link the upright torque acts on. The first link above the pelvis unless changed.</summary>
    public int TorsoLinkIndex { get; set; } = 1;

    /// <summary>
    /// How much of the commanded pose strength a falling character keeps. The default leaves the
    /// body limp, so it drops and folds on the ground; raise it while a fall animation steers the pose.
    /// </summary>
    public float FallingPoseStrength { get; set; } = 0.02f;

    private bool _falling;
    private AstraRagdollJointCommand[] _fallCommands = Array.Empty<AstraRagdollJointCommand>();

    /// <summary>
    /// True while the game has this character falling. Falls are the game's decision, not an
    /// outcome of physics: balance switches off and the joints keep only
    /// <see cref="FallingPoseStrength"/> of their commanded pose strength. Clear it when the game
    /// blends into a get-up or places the character on its feet.
    /// </summary>
    public bool Falling
    {
        get => _falling;
        set => _falling = value;
    }

    /// <summary>
    /// Makes the character fall and sends it on its way: <paramref name="impulse"/> is applied to
    /// the pelvis in newton seconds, so the whole body carries the push instead of only the link
    /// that was hit. Pass zero for a fall in place.
    /// </summary>
    public void BeginFall(Vector3 impulse)
    {
        Falling = true;
        if (impulse.LengthSquared() > 0f)
        {
            ApplyImpulse(0, impulse);
        }
    }

    private float _restHeight;

    public bool IsSpawned => _articulation > 0;

    /// <summary>Wall time of the last step, in milliseconds.</summary>
    public double LastStepMilliseconds { get; private set; }

    public int LinkCount => _linkHandles.Length;

    public int JointCount => _jointIds.Length;

    /// <summary>Target and strength for every joint, in link order without the root. Write here between steps.</summary>
    public Span<AstraRagdollJointCommand> Commands => _commands;

    public override void _PhysicsProcess(double delta)
    {
        if (AutoTick)
        {
            Tick();
        }
    }

    public override void _ExitTree()
    {
        Despawn();
    }

    /// <summary>
    /// Creates the articulation in the current world at <paramref name="origin"/>, in the rest pose.
    /// Returns false when the engine cannot create it; throws when the definition is not a ragdoll.
    /// </summary>
    public bool Spawn(AstraRagdollDefinition definition, Vector3 origin) =>
        Spawn(definition, origin, Godot.Quaternion.Identity);

    /// <summary>
    /// Spawns the articulation with its root at <paramref name="origin"/>, turned by <paramref name="orientation"/>.
    /// Every link is turned by the same orientation, so the joint anchors and limits stay in definition space.
    /// </summary>
    public bool Spawn(AstraRagdollDefinition definition, Vector3 origin, Godot.Quaternion orientation)
    {
        ArgumentNullException.ThrowIfNull(definition);
        IReadOnlyList<AstraRagdollLink> links = definition.Links;
        if (links.Count is < 1 or > 255)
        {
            throw new ArgumentException("A ragdoll needs between 1 and 255 links.", nameof(definition));
        }

        int roots = 0;
        for (int i = 0; i < links.Count; i++)
        {
            AstraRagdollLink link = links[i];
            if (link.ParentIndex >= i)
            {
                throw new ArgumentException($"Link {link.Name}: a link's parent must come before it.", nameof(definition));
            }

            roots += link.ParentIndex < 0 ? 1 : 0;
            if (link.CapsuleRadius <= 0f || link.CapsuleHeight <= 0f || link.Mass <= 0f
                || !IsFinite(link.Position) || !IsFinite(link.JointPosition) || !IsFinite(link.LowerLimit) || !IsFinite(link.UpperLimit))
            {
                throw new ArgumentException($"Link {link.Name}: size, mass and pose must be finite and positive.", nameof(definition));
            }
        }

        if (roots != 1)
        {
            throw new ArgumentException("A ragdoll needs exactly one root link.", nameof(definition));
        }

        if (!IsInsideTree())
        {
            throw new InvalidOperationException("Add the ragdoll to the scene tree before spawning it.");
        }

        Despawn();
        if (!AstraPhysxArticulation.IsAvailable || !AstraActiveRagdollAbi.IsAvailable)
        {
            return false;
        }

        _definition = definition;
        Godot.Basis basis = new(orientation);
        Vector3 rootOffset = basis * new Vector3(links[0].Position.X, links[0].Position.Y, links[0].Position.Z);
        _restHeight = origin.Y + rootOffset.Y;
        int linkCount = links.Count;
        int jointCount = linkCount - 1;
        _linkHandles = new int[linkCount];
        _jointIds = new int[jointCount];
        _jointChildren = new int[jointCount];
        _jointParents = new int[jointCount];
        _joints = new AstraRagdollJoint[jointCount];
        _commands = new AstraRagdollJointCommand[jointCount];
        Array.Fill(_commands, AstraRagdollJointCommand.Hold);
        _fallCommands = new AstraRagdollJointCommand[jointCount];
        _jointStates = new AstraRagdollJointState[jointCount];
        _drives = new AstraRagdollDrive[jointCount];
        _driveCommands = new AstraJointDriveCommand[jointCount];
        _brakeTorque = new float[jointCount * 3];
        _linkStates = new AstraLinkState[linkCount];
        _driveCount = 0;

        ulong space = GetViewport().FindWorld3D().Space.Id;
        _articulation = AstraPhysxArticulation.Create(space, linkCount, disableSelfCollision: true);
        if (_articulation <= 0)
        {
            return Fail("The engine could not create the articulation.");
        }

        for (int i = 0; i < linkCount; i++)
        {
            AstraRagdollLink link = links[i];
            Numerics.Vector3 parentAnchor = Numerics.Vector3.Zero;
            if (i > 0)
            {
                AstraRagdollLink parent = links[link.ParentIndex];
                parentAnchor = new Numerics.Vector3(
                    link.JointPosition.X - parent.Position.X,
                    link.JointPosition.Y - parent.Position.Y,
                    link.JointPosition.Z - parent.Position.Z);
            }

            Vector3 offset = basis * new Vector3(link.Position.X, link.Position.Y, link.Position.Z);
            Numerics.Vector3 position = new(origin.X + offset.X, origin.Y + offset.Y, origin.Z + offset.Z);
            Numerics.Quaternion rotation = new(orientation.X, orientation.Y, orientation.Z, orientation.W);
            int handle = AstraPhysxArticulation.AddCapsuleLink(_articulation, i == 0 ? 0 : _linkHandles[link.ParentIndex],
                AstraPhysxArticulation.Describe(link, position, rotation, parentAnchor, definition.CollisionLayer, definition.CollisionMask));
            if (handle <= 0)
            {
                return Fail($"The engine could not add link {link.Name}.");
            }

            _linkHandles[i] = handle;
            if (i > 0)
            {
                if (AstraPhysxArticulation.SetLinkArmature(handle, link.JointArmature) != 0)
                {
                    return Fail($"The engine could not set the joint armature of link {link.Name}.");
                }

                int joint = i - 1;
                _jointIds[joint] = handle;
                _jointChildren[joint] = i;
                _jointParents[joint] = link.ParentIndex;
                _joints[joint] = new AstraRagdollJoint(link.Stiffness, link.Damping, link.TorqueLimit, link.LowerLimit, link.UpperLimit);
            }
        }

        if (AstraPhysxArticulation.AddToScene(_articulation, space) != 0)
        {
            return Fail("The engine could not add the articulation to the world.");
        }

        return true;
    }

    /// <summary>Moves the whole ragdoll so its root sits at <paramref name="origin"/>, turned by <paramref name="orientation"/>. Joint angles are kept.</summary>
    public bool Teleport(Vector3 origin, Godot.Quaternion orientation)
    {
        if (_articulation <= 0 || _definition == null)
        {
            return false;
        }

        Godot.Basis basis = new(orientation);
        AstraRagdollVector3 rootLocal = _definition.Links[0].Position;
        Vector3 rootOffset = basis * new Vector3(rootLocal.X, rootLocal.Y, rootLocal.Z);
        Vector3 rootPosition = origin + rootOffset;
        _restHeight = rootPosition.Y;
        return AstraPhysxArticulation.TeleportRoot(
            _articulation,
            new Numerics.Vector3(rootPosition.X, rootPosition.Y, rootPosition.Z),
            new Numerics.Quaternion(orientation.X, orientation.Y, orientation.Z, orientation.W),
            resetVelocities: true) == 0;
    }

    /// <summary>Removes the articulation. The ragdoll can be spawned again afterwards.</summary>
    public void Despawn()
    {
        if (_articulation > 0)
        {
            AstraPhysxArticulation.Destroy(_articulation);
        }

        _articulation = 0;
        _failed = false;
        LastStepMilliseconds = 0;
    }

    /// <summary>Reads the links, runs the actuation pass and applies the brake torques. Call once per physics tick.</summary>
    public void Tick()
    {
        if (!IsSpawned || _failed)
        {
            return;
        }

        long start = Stopwatch.GetTimestamp();
        // One call reads every link and hands the solver the drives computed from the previous reading.
        // The engine reports how many links it read.
        int read = AstraPhysxArticulation.SyncAndDrive(_articulation, _linkHandles, _linkStates, _driveCommands, _driveCount);
        if (read != _linkHandles.Length)
        {
            Fail($"The engine read {read} of {_linkHandles.Length} links.");
            return;
        }

        for (int joint = 0; joint < _jointIds.Length; joint++)
        {
            AstraLinkState child = _linkStates[_jointChildren[joint]];
            AstraLinkState parent = _linkStates[_jointParents[joint]];
            Godot.Quaternion parentRotation = ToGodot(parent.Rotation);
            // With unrotated joint frames a joint's rotation is its link relative to the parent link.
            Godot.Quaternion relative = parentRotation.Inverse() * ToGodot(child.Rotation);
            Godot.Vector3 spin = parentRotation.Inverse() * (ToGodot(child.AngularVelocity) - ToGodot(parent.AngularVelocity));
            _jointStates[joint] = new AstraRagdollJointState(
                new Numerics.Quaternion(relative.X, relative.Y, relative.Z, relative.W),
                new Numerics.Vector3(spin.X, spin.Y, spin.Z));
        }

        // A falling character keeps only part of its commanded pose strength.
        ReadOnlySpan<AstraRagdollJointCommand> commands = _commands;
        if (_falling)
        {
            for (int joint = 0; joint < _commands.Length; joint++)
            {
                AstraRagdollJointCommand command = _commands[joint];
                _fallCommands[joint] = new AstraRagdollJointCommand(command.TargetRotation, command.StiffnessScale * FallingPoseStrength, command.DampingScale * FallingPoseStrength);
            }

            commands = _fallCommands;
        }

        AstraAnimationResult result = AstraActiveRagdollAbi.Actuate(_joints, _jointIds, _jointStates, commands, _drives, _brakeTorque);
        if (result != AstraAnimationResult.Success)
        {
            Fail($"The actuation pass failed: {result}.");
            return;
        }

        // The drives reach the solver with the next reading, one physics tick later.
        for (int joint = 0; joint < _drives.Length; joint++)
        {
            AstraRagdollDrive drive = _drives[joint];
            // The brake near a joint limit goes into the drive's damping, which the solver integrates stably: up to
            // three times the damping. Applied as an outside torque it overshot on light links, held the pose and
            // kept a falling character upright.
            float brake = MathF.Max(MathF.Abs(_brakeTorque[joint * 3]),
                MathF.Max(MathF.Abs(_brakeTorque[joint * 3 + 1]), MathF.Abs(_brakeTorque[joint * 3 + 2])));
            float cushion = drive.TorqueLimit > 0f ? brake / drive.TorqueLimit : 0f;
            // A falling character keeps as little of the cushion as of its pose strength.
            if (_falling) cushion *= FallingPoseStrength;
            _driveCommands[joint] = new AstraJointDriveCommand
            {
                Joint = drive.Joint,
                Enabled = drive.Enabled,
                TargetRotation = drive.TargetRotation,
                Stiffness = drive.Stiffness,
                Damping = drive.Damping * (1f + cushion),
                TorqueLimit = drive.TorqueLimit,
            };
        }

        _driveCount = _drives.Length;

        // Balance: support the pelvis and turn the torso upright while the character stands.
        if (BalanceEnabled && !_falling && AstraActiveRagdollAbi.SupportsBalance)
        {
            AstraLinkState pelvis = _linkStates[0];
            int torsoIndex = Math.Clamp(TorsoLinkIndex, 0, _linkStates.Length - 1);
            AstraLinkState torso = _linkStates[torsoIndex];
            var state = new AstraRagdollBalanceState
            {
                Position = pelvis.Position,
                Rotation = pelvis.Rotation,
                LinearVelocity = pelvis.LinearVelocity,
                AngularVelocity = pelvis.AngularVelocity,
                TorsoRotation = torso.Rotation,
                TorsoAngularVelocity = torso.AngularVelocity,
            };
            if (AstraActiveRagdollAbi.Stabilize(Balance with { RestHeight = _restHeight }, state, out Numerics.Vector3 force, out Numerics.Vector3 torque) == AstraAnimationResult.Success)
            {
                if (force.LengthSquared() > 1e-6f)
                {
                    AstraPhysxArticulation.Apply(_linkHandles[0], AstraPhysxArticulation.Push.Force, force);
                }

                if (torque.LengthSquared() > 1e-6f)
                {
                    AstraPhysxArticulation.Apply(_linkHandles[torsoIndex], AstraPhysxArticulation.Push.Torque, torque);
                }
            }
        }

        LastStepMilliseconds = (Stopwatch.GetTimestamp() - start) * 1000.0 / Stopwatch.Frequency;
    }

    /// <summary>
    /// Reads the link states without driving or actuating, so poses and velocities are current after a spawn,
    /// a teleport or a physics step. <see cref="Tick"/> reads them too.
    /// </summary>
    public bool Refresh() =>
        IsSpawned && !_failed
        && AstraPhysxArticulation.SyncAndDrive(_articulation, _linkHandles, _linkStates, _driveCommands, 0) == _linkHandles.Length;

    /// <summary>World linear velocity of a link from the last read, in metres per second.</summary>
    public Vector3 GetLinkLinearVelocity(int linkIndex) => ToGodot(_linkStates[linkIndex].LinearVelocity);

    /// <summary>World angular velocity of a link from the last read, in radians per second.</summary>
    public Vector3 GetLinkAngularVelocity(int linkIndex) => ToGodot(_linkStates[linkIndex].AngularVelocity);

    /// <summary>The Godot body of one link as a <see cref="Rid"/>, so it can be passed to physics queries.</summary>
    public Rid GetLinkBodyRid(int linkIndex)
    {
        // Rid's id constructor is internal to GodotSharp; the struct holds only that id.
        ulong id = GetLinkBodyId(linkIndex);
        return System.Runtime.CompilerServices.Unsafe.As<ulong, Rid>(ref id);
    }

    /// <summary>World pose of a link from the last read.</summary>
    public Transform3D GetLinkPose(int linkIndex) =>
        new(new Basis(ToGodot(_linkStates[linkIndex].Rotation)), ToGodot(_linkStates[linkIndex].Position));

    /// <summary>Rotation of one joint from the last step: its link relative to the parent link, with the rest pose as identity.</summary>
    public Godot.Quaternion GetJointRotation(int jointIndex) => ToGodot(_jointStates[jointIndex].Rotation);

    /// <summary>Largest angle, in radians, between any joint's current rotation and its command.</summary>
    public float GetMaxJointErrorRadians()
    {
        float largest = 0f;
        for (int joint = 0; joint < _jointIds.Length; joint++)
        {
            Numerics.Quaternion target = _commands[joint].TargetRotation;
            Godot.Quaternion current = ToGodot(_jointStates[joint].Rotation);
            Godot.Quaternion error = current.IsNormalized() ? current.Inverse() * new Godot.Quaternion(target.X, target.Y, target.Z, target.W) : Godot.Quaternion.Identity;
            if (!error.IsNormalized())
            {
                error = Godot.Quaternion.Identity;
            }
            largest = MathF.Max(largest, 2f * MathF.Acos(Math.Clamp(MathF.Abs(error.W), 0f, 1f)));
        }

        return largest;
    }

    /// <summary>Applies a torque to one link in newton metres, in world space.</summary>
    public void ApplyTorque(int linkIndex, Vector3 torque) =>
        AstraPhysxArticulation.Apply(_linkHandles[linkIndex], AstraPhysxArticulation.Push.Torque, new Numerics.Vector3(torque.X, torque.Y, torque.Z));

    /// <summary>Pushes one link with a force in newtons, in world space.</summary>
    public void ApplyForce(int linkIndex, Vector3 force) =>
        AstraPhysxArticulation.Apply(_linkHandles[linkIndex], AstraPhysxArticulation.Push.Force, new Numerics.Vector3(force.X, force.Y, force.Z));

    /// <summary>Severs or restores one link. A severed link has its drive cut, hangs from its joint limits and stays attached.</summary>
    public void SetLinkSevered(int linkIndex, bool severed) =>
        AstraPhysxArticulation.SetLinkSevered(_linkHandles[linkIndex], severed);

    /// <summary>The Godot body RID id of one link, so hit and query code resolves to it. 0 when the ragdoll is not spawned.</summary>
    public ulong GetLinkBodyId(int linkIndex) => _linkHandles == null ? 0 : AstraPhysxArticulation.LinkBodyRid(_linkHandles[linkIndex]);

    /// <summary>Pushes one link with an impulse in newton seconds, in world space.</summary>
    public void ApplyImpulse(int linkIndex, Vector3 impulse) =>
        AstraPhysxArticulation.Apply(_linkHandles[linkIndex], AstraPhysxArticulation.Push.Impulse, new Numerics.Vector3(impulse.X, impulse.Y, impulse.Z));

    private bool Fail(string message)
    {
        if (!_failed)
        {
            GD.PushError($"AstraActiveRagdoll: {message}");
        }

        _failed = true;
        return false;
    }

    private static bool IsFinite(AstraRagdollVector3 value) =>
        float.IsFinite(value.X) && float.IsFinite(value.Y) && float.IsFinite(value.Z);

    private static Godot.Vector3 ToGodot(Numerics.Vector3 value) => new(value.X, value.Y, value.Z);

    private static Godot.Quaternion ToGodot(Numerics.Quaternion value) => new(value.X, value.Y, value.Z, value.W);
}
