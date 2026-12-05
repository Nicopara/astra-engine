using System;
using Godot;

namespace Astra.Euphoria;

public enum EuphoriaBodyId : int
{
    Buttocks = 0,
    Spine0 = 1,
    Spine1 = 2,
    Spine2 = 3,
    Spine3 = 4,
    NeckLower = 5,
    Head = 6,
    ClavicleLeft = 7,
    UpperArmLeft = 8,
    LowerArmLeft = 9,
    HandLeft = 10,
    ClavicleRight = 11,
    UpperArmRight = 12,
    LowerArmRight = 13,
    HandRight = 14,
    ThighLeft = 15,
    ShinLeft = 16,
    FootLeft = 17,
    ThighRight = 18,
    ShinRight = 19,
    FootRight = 20
}

public enum EuphoriaJointId : int
{
    Spine0 = 0,
    Spine1 = 1,
    Spine2 = 2,
    Spine3 = 3,
    NeckLower = 4,
    NeckUpper = 5,
    ClavicleLeft = 6,
    ShoulderLeft = 7,
    ElbowLeft = 8,
    WristLeft = 9,
    ClavicleRight = 10,
    ShoulderRight = 11,
    ElbowRight = 12,
    WristRight = 13,
    HipLeft = 14,
    KneeLeft = 15,
    AnkleLeft = 16,
    HipRight = 17,
    KneeRight = 18,
    AnkleRight = 19
}

public enum EuphoriaJointKind : byte
{
    ThreeDofBall = 0,
    OneDofHinge = 1
}

[Flags]
public enum EuphoriaJointMask : uint
{
    None = 0,
    Spine = 1 << 0,
    NeckHead = 1 << 1,
    LeftArm = 1 << 2,
    RightArm = 1 << 3,
    LeftLeg = 1 << 4,
    RightLeg = 1 << 5,
    Arms = LeftArm | RightArm,
    Legs = LeftLeg | RightLeg,
    UpperBody = Spine | NeckHead | Arms,
    FullBody = Spine | NeckHead | Arms | Legs
}

public readonly struct EuphoriaBodySpec
{
    public readonly EuphoriaBodyId Id;
    public readonly string Name;
    public readonly int ParentBodyIndex;
    public readonly float MassKg;
    public readonly Vector3 DefaultLocalOffset;
    public readonly float CapsuleRadius;
    public readonly float CapsuleHeight;
    public readonly string[] BoneAliases;

    public EuphoriaBodySpec(EuphoriaBodyId id, string name, int parentBody, float massKg, Vector3 localOffset, float r, float h, string[] aliases)
    {
        Id = id;
        Name = name;
        ParentBodyIndex = parentBody;
        MassKg = massKg;
        DefaultLocalOffset = localOffset;
        CapsuleRadius = r;
        CapsuleHeight = h;
        BoneAliases = aliases;
    }
}

public readonly struct EuphoriaJointSpec
{
    public readonly EuphoriaJointId Id;
    public readonly string Name;
    public readonly EuphoriaBodyId ParentBody;
    public readonly EuphoriaBodyId ChildBody;
    public readonly EuphoriaJointKind Kind;
    public readonly EuphoriaJointMask GroupMask;
    public readonly Vector3 LocalPivotOnChild;
    public readonly float Lean1MinDeg;
    public readonly float Lean1MaxDeg;
    public readonly float Lean2MinDeg;
    public readonly float Lean2MaxDeg;
    public readonly float TwistMinDeg;
    public readonly float TwistMaxDeg;
    public readonly float StrengthWeight;
    public readonly float DefaultOpposeGravity;

    public EuphoriaJointSpec(
        EuphoriaJointId id, string name, EuphoriaBodyId parent, EuphoriaBodyId child,
        EuphoriaJointKind kind, EuphoriaJointMask mask, Vector3 pivotOnChild,
        float l1Min, float l1Max, float l2Min, float l2Max, float twMin, float twMax,
        float strWeight, float opposeG)
    {
        Id = id; Name = name; ParentBody = parent; ChildBody = child;
        Kind = kind; GroupMask = mask; LocalPivotOnChild = pivotOnChild;
        Lean1MinDeg = l1Min; Lean1MaxDeg = l1Max;
        Lean2MinDeg = l2Min; Lean2MaxDeg = l2Max;
        TwistMinDeg = twMin; TwistMaxDeg = twMax;
        StrengthWeight = strWeight; DefaultOpposeGravity = opposeG;
    }

    public AstraEuphoriaJointSpecNative ToNativeSpec() => new()
    {
        ParentBody = (int)ParentBody,
        ChildBody = (int)ChildBody,
        Kind = (byte)Kind,
        Lean1MinRad = Mathf.DegToRad(Lean1MinDeg),
        Lean1MaxRad = Mathf.DegToRad(Lean1MaxDeg),
        Lean2MinRad = Mathf.DegToRad(Lean2MinDeg),
        Lean2MaxRad = Mathf.DegToRad(Lean2MaxDeg),
        TwistMinRad = Mathf.DegToRad(TwistMinDeg),
        TwistMaxRad = Mathf.DegToRad(TwistMaxDeg)
    };
}

/// <summary>
/// Canonical 21-body / 20-joint articulated humanoid definition totaling 77.7 kg.
/// </summary>
public static class EuphoriaRigTopology
{
    public const int BodyCount = 21;
    public const int JointCount = 20;

    public static readonly EuphoriaBodySpec[] Bodies = new EuphoriaBodySpec[BodyCount]
    {
        new(EuphoriaBodyId.Buttocks,      "Buttocks",       -1, 11.5f, new Vector3(0f, 0.95f, 0f),    0.14f, 0.28f, new[] { "hips", "pelvis", "buttocks", "root" }),
        new(EuphoriaBodyId.Spine0,        "Spine_0",         0,  6.8f, new Vector3(0f, 0.12f, 0f),    0.13f, 0.24f, new[] { "spine", "spine_0", "spine0", "spine_01" }),
        new(EuphoriaBodyId.Spine1,        "Spine_1",         1,  7.0f, new Vector3(0f, 0.13f, 0f),    0.13f, 0.24f, new[] { "spine1", "spine_1", "spine_02" }),
        new(EuphoriaBodyId.Spine2,        "Spine_2",         2,  7.4f, new Vector3(0f, 0.13f, 0f),    0.14f, 0.26f, new[] { "spine2", "spine_2", "spine_03", "chest" }),
        new(EuphoriaBodyId.Spine3,        "Spine_3",         3,  7.8f, new Vector3(0f, 0.14f, 0f),    0.15f, 0.28f, new[] { "spine3", "spine_3", "upperchest", "upper_chest" }),
        new(EuphoriaBodyId.NeckLower,     "Neck_Lower",      4,  1.4f, new Vector3(0f, 0.12f, 0f),    0.06f, 0.14f, new[] { "neck", "neck_01", "neck_lower" }),
        new(EuphoriaBodyId.Head,          "Head",            5,  4.6f, new Vector3(0f, 0.14f, 0f),    0.10f, 0.22f, new[] { "head" }),

        new(EuphoriaBodyId.ClavicleLeft,  "Clavicle_Left",   4,  1.0f, new Vector3(-0.11f, 0.06f, 0f), 0.05f, 0.14f, new[] { "leftshoulder", "clavicle_l", "claviclel", "shoulder.l", "clavicle_left" }),
        new(EuphoriaBodyId.UpperArmLeft,  "UpperArm_Left",   7,  2.2f, new Vector3(-0.18f, -0.06f, 0f),0.055f,0.28f, new[] { "leftupperarm", "leftarm", "upperarm_l", "upperarml", "upper_arm.l", "upperarm_left" }),
        new(EuphoriaBodyId.LowerArmLeft,  "LowerArm_Left",   8,  1.5f, new Vector3(-0.24f, -0.04f, 0f),0.048f,0.26f, new[] { "leftlowerarm", "leftforearm", "lowerarm_l", "lowerarml", "forearm.l", "lowerarm_left" }),
        new(EuphoriaBodyId.HandLeft,      "Hand_Left",       9,  0.6f, new Vector3(-0.18f, 0f, 0f),    0.045f,0.14f, new[] { "lefthand", "hand_l", "handl", "hand.l", "hand_left" }),

        new(EuphoriaBodyId.ClavicleRight, "Clavicle_Right",  4,  1.0f, new Vector3(0.11f, 0.06f, 0f),  0.05f, 0.14f, new[] { "rightshoulder", "clavicle_r", "clavicler", "shoulder.r", "clavicle_right" }),
        new(EuphoriaBodyId.UpperArmRight, "UpperArm_Right", 11,  2.2f, new Vector3(0.18f, -0.06f, 0f), 0.055f,0.28f, new[] { "rightupperarm", "rightarm", "upperarm_r", "upperarmr", "upper_arm.r", "upperarm_right" }),
        new(EuphoriaBodyId.LowerArmRight, "LowerArm_Right", 12,  1.5f, new Vector3(0.24f, -0.04f, 0f), 0.048f,0.26f, new[] { "rightlowerarm", "rightforearm", "lowerarm_r", "lowerarmr", "forearm.r", "lowerarm_right" }),
        new(EuphoriaBodyId.HandRight,     "Hand_Right",     13,  0.6f, new Vector3(0.18f, 0f, 0f),     0.045f,0.14f, new[] { "righthand", "hand_r", "handr", "hand.r", "hand_right" }),

        new(EuphoriaBodyId.ThighLeft,     "Thigh_Left",      0,  5.8f, new Vector3(-0.11f, -0.22f, 0f),0.085f,0.42f, new[] { "leftupperleg", "leftupleg", "thigh_l", "thighl", "thigh.l", "thigh_left" }),
        new(EuphoriaBodyId.ShinLeft,      "Shin_Left",      15,  3.4f, new Vector3(0f, -0.40f, 0f),    0.068f,0.40f, new[] { "leftlowerleg", "leftleg", "calf_l", "calfl", "shin.l", "shin_left" }),
        new(EuphoriaBodyId.FootLeft,      "Foot_Left",      16,  1.1f, new Vector3(0f, -0.295f, -0.045f), 0.055f,0.22f, new[] { "leftfoot", "foot_l", "footl", "foot.l", "foot_left" }),

        new(EuphoriaBodyId.ThighRight,    "Thigh_Right",     0,  5.8f, new Vector3(0.11f, -0.22f, 0f), 0.085f,0.42f, new[] { "rightupperleg", "rightupleg", "thigh_r", "thighr", "thigh.r", "thigh_right" }),
        new(EuphoriaBodyId.ShinRight,     "Shin_Right",     18,  3.4f, new Vector3(0f, -0.40f, 0f),    0.068f,0.40f, new[] { "rightlowerleg", "rightleg", "calf_r", "calfr", "shin.r", "shin_right" }),
        new(EuphoriaBodyId.FootRight,     "Foot_Right",     19,  1.1f, new Vector3(0f, -0.295f, -0.045f), 0.055f,0.22f, new[] { "rightfoot", "foot_r", "footr", "foot.r", "foot_right" })
    };

    public static readonly EuphoriaJointSpec[] Joints = new EuphoriaJointSpec[JointCount]
    {
        new(EuphoriaJointId.Spine0,        "spine_0",        EuphoriaBodyId.Buttocks,      EuphoriaBodyId.Spine0,        EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.Spine,    new Vector3(0f, -0.06f, 0f),  -24, 30, -22, 22, -20, 20, 1.15f, 0.92f),
        new(EuphoriaJointId.Spine1,        "spine_1",        EuphoriaBodyId.Spine0,        EuphoriaBodyId.Spine1,        EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.Spine,    new Vector3(0f, -0.06f, 0f),  -22, 28, -20, 20, -20, 20, 1.10f, 0.92f),
        new(EuphoriaJointId.Spine2,        "spine_2",        EuphoriaBodyId.Spine1,        EuphoriaBodyId.Spine2,        EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.Spine,    new Vector3(0f, -0.06f, 0f),  -20, 26, -18, 18, -22, 22, 1.05f, 0.90f),
        new(EuphoriaJointId.Spine3,        "spine_3",        EuphoriaBodyId.Spine2,        EuphoriaBodyId.Spine3,        EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.Spine,    new Vector3(0f, -0.07f, 0f),  -20, 24, -18, 18, -22, 22, 1.00f, 0.90f),
        new(EuphoriaJointId.NeckLower,     "neck_lower",     EuphoriaBodyId.Spine3,        EuphoriaBodyId.NeckLower,     EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.NeckHead, new Vector3(0f, -0.05f, 0f),  -30, 35, -25, 25, -45, 45, 0.65f, 0.90f),
        new(EuphoriaJointId.NeckUpper,     "neck_upper",     EuphoriaBodyId.NeckLower,     EuphoriaBodyId.Head,          EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.NeckHead, new Vector3(0f, -0.07f, 0f),  -35, 35, -30, 30, -45, 45, 0.60f, 0.90f),

        new(EuphoriaJointId.ClavicleLeft,  "clavicle_left",  EuphoriaBodyId.Spine3,        EuphoriaBodyId.ClavicleLeft,  EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.LeftArm,  new Vector3(0.05f, 0f, 0f),   -22, 22, -20, 25, -15, 15, 0.55f, 0.85f),
        new(EuphoriaJointId.ShoulderLeft,  "shoulder_left",  EuphoriaBodyId.ClavicleLeft,  EuphoriaBodyId.UpperArmLeft,  EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.LeftArm,  new Vector3(0.11f, 0f, 0f),  -110, 145, -85, 115, -75, 75, 0.72f, 0.88f),
        new(EuphoriaJointId.ElbowLeft,     "elbow_left",     EuphoriaBodyId.UpperArmLeft,  EuphoriaBodyId.LowerArmLeft,  EuphoriaJointKind.OneDofHinge,  EuphoriaJointMask.LeftArm,  new Vector3(0.12f, 0f, 0f),     0, 145,   0,   0,   0,  0, 0.58f, 0.85f),
        new(EuphoriaJointId.WristLeft,     "wrist_left",     EuphoriaBodyId.LowerArmLeft,  EuphoriaBodyId.HandLeft,      EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.LeftArm,  new Vector3(0.07f, 0f, 0f),   -65, 65, -35, 35, -45, 45, 0.35f, 0.80f),

        new(EuphoriaJointId.ClavicleRight, "clavicle_right", EuphoriaBodyId.Spine3,        EuphoriaBodyId.ClavicleRight, EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.RightArm, new Vector3(-0.05f, 0f, 0f),  -22, 22, -25, 20, -15, 15, 0.55f, 0.85f),
        new(EuphoriaJointId.ShoulderRight, "shoulder_right", EuphoriaBodyId.ClavicleRight, EuphoriaBodyId.UpperArmRight, EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.RightArm, new Vector3(-0.11f, 0f, 0f), -110, 145, -115, 85, -75, 75, 0.72f, 0.88f),
        new(EuphoriaJointId.ElbowRight,    "elbow_right",    EuphoriaBodyId.UpperArmRight, EuphoriaBodyId.LowerArmRight, EuphoriaJointKind.OneDofHinge,  EuphoriaJointMask.RightArm, new Vector3(-0.12f, 0f, 0f),    0, 145,   0,   0,   0,  0, 0.58f, 0.85f),
        new(EuphoriaJointId.WristRight,    "wrist_right",    EuphoriaBodyId.LowerArmRight, EuphoriaBodyId.HandRight,     EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.RightArm, new Vector3(-0.07f, 0f, 0f),  -65, 65, -35, 35, -45, 45, 0.35f, 0.80f),

        new(EuphoriaJointId.HipLeft,       "hip_left",       EuphoriaBodyId.Buttocks,      EuphoriaBodyId.ThighLeft,     EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.LeftLeg,  new Vector3(0f, 0.20f, 0f),   -45, 115, -45, 35, -45, 45, 1.35f, 0.90f),
        new(EuphoriaJointId.KneeLeft,      "knee_left",      EuphoriaBodyId.ThighLeft,     EuphoriaBodyId.ShinLeft,      EuphoriaJointKind.OneDofHinge,  EuphoriaJointMask.LeftLeg,  new Vector3(0f, 0.19f, 0f),  -140,   0,   0,   0,   0,  0, 1.25f, 0.90f),
        new(EuphoriaJointId.AnkleLeft,     "ankle_left",     EuphoriaBodyId.ShinLeft,      EuphoriaBodyId.FootLeft,      EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.LeftLeg,  new Vector3(0f, 0.065f, 0.045f),-45, 45, -25, 25, -20, 20, 1.05f, 0.90f),

        new(EuphoriaJointId.HipRight,      "hip_right",      EuphoriaBodyId.Buttocks,      EuphoriaBodyId.ThighRight,    EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.RightLeg, new Vector3(0f, 0.20f, 0f),   -45, 115, -35, 45, -45, 45, 1.35f, 0.90f),
        new(EuphoriaJointId.KneeRight,     "knee_right",     EuphoriaBodyId.ThighRight,    EuphoriaBodyId.ShinRight,     EuphoriaJointKind.OneDofHinge,  EuphoriaJointMask.RightLeg, new Vector3(0f, 0.19f, 0f),  -140,   0,   0,   0,   0,  0, 1.25f, 0.90f),
        new(EuphoriaJointId.AnkleRight,    "ankle_right",    EuphoriaBodyId.ShinRight,     EuphoriaBodyId.FootRight,     EuphoriaJointKind.ThreeDofBall, EuphoriaJointMask.RightLeg, new Vector3(0f, 0.065f, 0.045f),-45, 45, -25, 25, -20, 20, 1.05f, 0.90f)
    };

    public static readonly int[] ParentBodyIndices = BuildParentIndices();
    public static readonly int[] JointChildBodyIndices = BuildJointChildIndices();
    public static readonly AstraEuphoriaJointSpecNative[] NativeJointSpecs = BuildNativeSpecs();

    private static int[] BuildParentIndices()
    {
        var arr = new int[BodyCount];
        for (int i = 0; i < BodyCount; i++) arr[i] = Bodies[i].ParentBodyIndex;
        return arr;
    }

    private static int[] BuildJointChildIndices()
    {
        var arr = new int[JointCount];
        for (int j = 0; j < JointCount; j++) arr[j] = (int)Joints[j].ChildBody;
        return arr;
    }

    private static AstraEuphoriaJointSpecNative[] BuildNativeSpecs()
    {
        var arr = new AstraEuphoriaJointSpecNative[JointCount];
        for (int j = 0; j < JointCount; j++) arr[j] = Joints[j].ToNativeSpec();
        return arr;
    }
}
