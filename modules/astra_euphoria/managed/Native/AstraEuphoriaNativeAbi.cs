using System;
using System.Runtime.InteropServices;

namespace Astra.Euphoria;

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaVec3
{
    public float X, Y, Z;
    public AstraEuphoriaVec3(float x, float y, float z) { X = x; Y = y; Z = z; }
    public static AstraEuphoriaVec3 FromGodot(Godot.Vector3 v) => new(v.X, v.Y, v.Z);
    public readonly Godot.Vector3 ToGodot() => new(X, Y, Z);
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaQuat
{
    public float X, Y, Z, W;
    public AstraEuphoriaQuat(float x, float y, float z, float w) { X = x; Y = y; Z = z; W = w; }
    public static AstraEuphoriaQuat FromGodot(Godot.Quaternion q) => new(q.X, q.Y, q.Z, q.W);
    public readonly Godot.Quaternion ToGodot() => new(X, Y, Z, W);
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaJointSpecNative
{
    public int ParentBody;
    public int ChildBody;
    public byte Kind;
    public byte Pad0, Pad1, Pad2;
    public float Lean1MinRad, Lean1MaxRad;
    public float Lean2MinRad, Lean2MaxRad;
    public float TwistMinRad, TwistMaxRad;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaJointDriveInput
{
    public AstraEuphoriaQuat QParent;
    public AstraEuphoriaQuat QChild;
    public AstraEuphoriaQuat QBind;
    public AstraEuphoriaQuat QParentFrame;
    public AstraEuphoriaVec3 AngVelParent;
    public AstraEuphoriaVec3 AngVelChild;
    public AstraEuphoriaVec3 DesiredAngVel;
    public float DesiredLean1Rad;
    public float DesiredLean2Rad;
    public float DesiredTwistRad;
    public float Strength;
    public float Damping;
    public float SoftLimitThreshold01;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaJointDriveOutput
{
    public AstraEuphoriaQuat QLocalActual;
    public AstraEuphoriaQuat QTargetLocal;
    public AstraEuphoriaVec3 ActualRad;
    public AstraEuphoriaVec3 TorqueWorld;
    public float LimitProximity01;
    public float AppliedTorqueNm;
}

[StructLayout(LayoutKind.Sequential)]
public struct AstraEuphoriaKinestheticsOut
{
    public float TotalMass;
    public AstraEuphoriaVec3 ComWorld;
    public AstraEuphoriaVec3 ComVelWorld;
    public AstraEuphoriaVec3 CapturePointWorld;
    public float CaptureErrorM;
}

public static unsafe class AstraEuphoriaNativeAbi
{
    private static readonly delegate* unmanaged[Cdecl]<uint> AbiVersionFn;
    private static readonly delegate* unmanaged[Cdecl]<AstraEuphoriaJointSpecNative*, AstraEuphoriaJointDriveInput*, int, float, byte, float, AstraEuphoriaJointDriveOutput*, int> SolveSwingTwistBatchFn;
    private static readonly delegate* unmanaged[Cdecl]<int*, float*, AstraEuphoriaVec3*, int, int*, AstraEuphoriaVec3*, float*, int, float, float, float, float*, AstraEuphoriaVec3*, AstraEuphoriaVec3*, int> SolveGravityCompFn;
    private static readonly delegate* unmanaged[Cdecl]<float*, AstraEuphoriaVec3*, AstraEuphoriaVec3*, int, float, float, AstraEuphoriaVec3*, AstraEuphoriaKinestheticsOut*, int> ComputeKinestheticsFn;

    public static uint NativeVersion { get; }
    public static bool IsNativeAvailable => AbiVersionFn != null && SolveSwingTwistBatchFn != null;
    public static string AbiMode => IsNativeAvailable ? "native_v1" : "managed_fallback";

    static AstraEuphoriaNativeAbi()
    {
        if (Environment.GetEnvironmentVariable("ASTRA_DISABLE_EUPHORIA_ABI") == "1"
            || sizeof(AstraEuphoriaVec3) != 12
            || sizeof(AstraEuphoriaQuat) != 16
            || sizeof(AstraEuphoriaJointSpecNative) != 36
            || sizeof(AstraEuphoriaJointDriveInput) != 124
            || sizeof(AstraEuphoriaJointDriveOutput) != 64
            || sizeof(AstraEuphoriaKinestheticsOut) != 44)
            return;

        nint main = NativeLibrary.GetMainProgramHandle();
        if (main == 0 || !NativeLibrary.TryGetExport(main, "astra_euphoria_abi_version", out nint verAddr))
            return;

        AbiVersionFn = (delegate* unmanaged[Cdecl]<uint>)verAddr;
        NativeVersion = AbiVersionFn();
        if (NativeVersion < 1) return;

        if (NativeLibrary.TryGetExport(main, "astra_euphoria_solve_swing_twist_batch", out nint stAddr))
            SolveSwingTwistBatchFn = (delegate* unmanaged[Cdecl]<AstraEuphoriaJointSpecNative*, AstraEuphoriaJointDriveInput*, int, float, byte, float, AstraEuphoriaJointDriveOutput*, int>)stAddr;
        if (NativeLibrary.TryGetExport(main, "astra_euphoria_solve_gravity_comp", out nint gcAddr))
            SolveGravityCompFn = (delegate* unmanaged[Cdecl]<int*, float*, AstraEuphoriaVec3*, int, int*, AstraEuphoriaVec3*, float*, int, float, float, float, float*, AstraEuphoriaVec3*, AstraEuphoriaVec3*, int>)gcAddr;
        if (NativeLibrary.TryGetExport(main, "astra_euphoria_compute_kinesthetics", out nint kinAddr))
            ComputeKinestheticsFn = (delegate* unmanaged[Cdecl]<float*, AstraEuphoriaVec3*, AstraEuphoriaVec3*, int, float, float, AstraEuphoriaVec3*, AstraEuphoriaKinestheticsOut*, int>)kinAddr;
    }

    public static bool SolveSwingTwistBatch(
        ReadOnlySpan<AstraEuphoriaJointSpecNative> specs,
        ReadOnlySpan<AstraEuphoriaJointDriveInput> inputs,
        float maxTorqueNm,
        bool enableVelFf,
        float velFfGain,
        Span<AstraEuphoriaJointDriveOutput> outputs)
    {
        if (specs.IsEmpty || inputs.Length < specs.Length || outputs.Length < specs.Length)
            return false;

        if (SolveSwingTwistBatchFn != null)
        {
            fixed (AstraEuphoriaJointSpecNative* sPtr = specs)
            fixed (AstraEuphoriaJointDriveInput* iPtr = inputs)
            fixed (AstraEuphoriaJointDriveOutput* oPtr = outputs)
            {
                return SolveSwingTwistBatchFn(sPtr, iPtr, specs.Length, maxTorqueNm, enableVelFf ? (byte)1 : (byte)0, velFfGain, oPtr) == 1;
            }
        }

        return SolveSwingTwistBatchManaged(specs, inputs, maxTorqueNm, enableVelFf, velFfGain, outputs);
    }

    public static bool SolveGravityComp(
        ReadOnlySpan<int> parentIndices,
        ReadOnlySpan<float> bodyMasses,
        ReadOnlySpan<AstraEuphoriaVec3> bodyPosWorld,
        ReadOnlySpan<int> jointChildBodies,
        ReadOnlySpan<AstraEuphoriaVec3> jointPivotsWorld,
        ReadOnlySpan<float> opposeGravity01,
        float airborneScale,
        float gravityMag,
        float maxTorqueNm,
        Span<float> outSubtreeMass,
        Span<AstraEuphoriaVec3> outSubtreeCom,
        Span<AstraEuphoriaVec3> outJointCompTorque)
    {
        int bodyCount = parentIndices.Length;
        int jointCount = jointChildBodies.Length;
        if (bodyCount <= 0 || bodyMasses.Length < bodyCount || bodyPosWorld.Length < bodyCount
            || outSubtreeMass.Length < bodyCount || outSubtreeCom.Length < bodyCount)
            return false;

        if (SolveGravityCompFn != null)
        {
            fixed (int* pPtr = parentIndices)
            fixed (float* mPtr = bodyMasses)
            fixed (AstraEuphoriaVec3* posPtr = bodyPosWorld)
            fixed (int* jcPtr = jointChildBodies)
            fixed (AstraEuphoriaVec3* jpPtr = jointPivotsWorld)
            fixed (float* oppPtr = opposeGravity01)
            fixed (float* smPtr = outSubtreeMass)
            fixed (AstraEuphoriaVec3* scPtr = outSubtreeCom)
            fixed (AstraEuphoriaVec3* jtPtr = outJointCompTorque)
            {
                return SolveGravityCompFn(pPtr, mPtr, posPtr, bodyCount, jcPtr, jpPtr, oppPtr, jointCount, airborneScale, gravityMag, maxTorqueNm, smPtr, scPtr, jtPtr) == 1;
            }
        }

        for (int i = 0; i < bodyCount; i++)
        {
            outSubtreeMass[i] = MathF.Max(0f, bodyMasses[i]);
            outSubtreeCom[i] = bodyPosWorld[i];
        }
        for (int i = bodyCount - 1; i >= 1; i--)
        {
            int p = parentIndices[i];
            if ((uint)p >= (uint)bodyCount) continue;
            float mc = outSubtreeMass[i];
            if (mc <= 0.0001f) continue;
            float mp = outSubtreeMass[p];
            float mComb = mp + mc;
            if (mComb > 0.0001f)
            {
                var comP = outSubtreeCom[p].ToGodot();
                var comC = outSubtreeCom[i].ToGodot();
                outSubtreeCom[p] = AstraEuphoriaVec3.FromGodot((comP * mp + comC * mc) / mComb);
                outSubtreeMass[p] = mComb;
            }
        }
        if (jointCount > 0 && outJointCompTorque.Length >= jointCount)
        {
            float air = Math.Clamp(airborneScale, 0f, 1f);
            for (int j = 0; j < jointCount; j++)
            {
                float eff = Math.Clamp(opposeGravity01[j], 0f, 1f) * air;
                int child = jointChildBodies[j];
                if (eff <= 0.001f || (uint)child >= (uint)bodyCount || outSubtreeMass[child] <= 0.001f)
                {
                    outJointCompTorque[j] = default;
                    continue;
                }
                float mSub = outSubtreeMass[child];
                var lever = outSubtreeCom[child].ToGodot() - jointPivotsWorld[j].ToGodot();
                var weight = new Godot.Vector3(0f, -mSub * gravityMag, 0f);
                var comp = -lever.Cross(weight) * eff;
                float len = comp.Length();
                if (len > maxTorqueNm && len > 1e-6f) comp *= maxTorqueNm / len;
                outJointCompTorque[j] = AstraEuphoriaVec3.FromGodot(comp);
            }
        }
        return true;
    }

    public static bool ComputeKinesthetics(
        ReadOnlySpan<float> bodyMasses,
        ReadOnlySpan<AstraEuphoriaVec3> bodyPosWorld,
        ReadOnlySpan<AstraEuphoriaVec3> bodyVelWorld,
        float comHeightM,
        float gravityMag,
        in AstraEuphoriaVec3 supportCenterWorld,
        out AstraEuphoriaKinestheticsOut result)
    {
        result = default;
        int n = bodyMasses.Length;
        if (n <= 0 || bodyPosWorld.Length < n || bodyVelWorld.Length < n)
            return false;

        if (ComputeKinestheticsFn != null)
        {
            fixed (float* mPtr = bodyMasses)
            fixed (AstraEuphoriaVec3* pPtr = bodyPosWorld)
            fixed (AstraEuphoriaVec3* vPtr = bodyVelWorld)
            fixed (AstraEuphoriaVec3* sPtr = &supportCenterWorld)
            fixed (AstraEuphoriaKinestheticsOut* oPtr = &result)
            {
                return ComputeKinestheticsFn(mPtr, pPtr, vPtr, n, comHeightM, gravityMag, sPtr, oPtr) == 1;
            }
        }

        float totalM = 0f;
        var posSum = Godot.Vector3.Zero;
        var velSum = Godot.Vector3.Zero;
        for (int i = 0; i < n; i++)
        {
            float m = MathF.Max(0f, bodyMasses[i]);
            if (m <= 0f) continue;
            totalM += m;
            posSum += bodyPosWorld[i].ToGodot() * m;
            velSum += bodyVelWorld[i].ToGodot() * m;
        }
        if (totalM <= 0.0001f) return false;

        var com = posSum / totalM;
        var comVel = velSum / totalM;
        float h = MathF.Max(comHeightM, 0.25f);
        float g = MathF.Max(gravityMag, 1f);
        float omega0 = MathF.Sqrt(g / h);
        var cp = new Godot.Vector3(com.X + comVel.X / omega0, com.Y, com.Z + comVel.Z / omega0);
        float dx = cp.X - supportCenterWorld.X;
        float dz = cp.Z - supportCenterWorld.Z;
        result = new AstraEuphoriaKinestheticsOut
        {
            TotalMass = totalM,
            ComWorld = AstraEuphoriaVec3.FromGodot(com),
            ComVelWorld = AstraEuphoriaVec3.FromGodot(comVel),
            CapturePointWorld = AstraEuphoriaVec3.FromGodot(cp),
            CaptureErrorM = MathF.Sqrt(dx * dx + dz * dz)
        };
        return true;
    }

    private static bool SolveSwingTwistBatchManaged(
        ReadOnlySpan<AstraEuphoriaJointSpecNative> specs,
        ReadOnlySpan<AstraEuphoriaJointDriveInput> inputs,
        float maxTorqueNm,
        bool enableVelFf,
        float velFfGain,
        Span<AstraEuphoriaJointDriveOutput> outputs)
    {
        for (int j = 0; j < specs.Length; j++)
        {
            ref readonly var sp = ref specs[j];
            ref readonly var inp = ref inputs[j];
            float desL1 = Math.Clamp(inp.DesiredLean1Rad, sp.Lean1MinRad, sp.Lean1MaxRad);
            float desL2 = sp.Kind == 1 ? 0f : Math.Clamp(inp.DesiredLean2Rad, sp.Lean2MinRad, sp.Lean2MaxRad);
            float desTw = sp.Kind == 1 ? 0f : Math.Clamp(inp.DesiredTwistRad, sp.TwistMinRad, sp.TwistMaxRad);

            var qp = inp.QParent.ToGodot().Normalized();
            var qc = inp.QChild.ToGodot().Normalized();
            var qb = inp.QBind.ToGodot().Normalized();
            var qpf = inp.QParentFrame.ToGodot().Normalized();

            var qLocalActual = (qpf.Inverse() * qp.Inverse() * qc * qb.Inverse() * qpf).Normalized();
            var actRad = DecomposeSwingTwist(qLocalActual);
            float n1 = NormalizeAngle(actRad.X, sp.Lean1MinRad, sp.Lean1MaxRad);
            float n2 = NormalizeAngle(actRad.Y, sp.Lean2MinRad, sp.Lean2MaxRad);
            float n3 = NormalizeAngle(actRad.Z, sp.TwistMinRad, sp.TwistMaxRad);
            float limitProx = MathF.Max(MathF.Abs(n1), MathF.Max(MathF.Abs(n2), MathF.Abs(n3)));

            float corrL1 = desL1, corrL2 = desL2, corrTw = desTw;
            float thresh = Math.Clamp(inp.SoftLimitThreshold01, 0.5f, 0.99f);
            if (limitProx > thresh)
            {
                float repT = Math.Clamp((limitProx - thresh) / MathF.Max(1f - thresh, 0.01f), 0f, 1f);
                corrL1 = desL1 + (0.5f * (sp.Lean1MinRad + sp.Lean1MaxRad) - desL1) * (repT * 0.35f);
                if (sp.Kind != 1)
                {
                    corrL2 = desL2 + (0.5f * (sp.Lean2MinRad + sp.Lean2MaxRad) - desL2) * (repT * 0.35f);
                    corrTw = desTw + (0.5f * (sp.TwistMinRad + sp.TwistMaxRad) - desTw) * (repT * 0.35f);
                }
            }

            var qTargetLocal = ComposeSwingTwist(corrL1, corrL2, corrTw);
            var qDesiredChild = (qp * qpf * qTargetLocal * qpf.Inverse() * qb).Normalized();
            var qErr = (qDesiredChild * qc.Inverse()).Normalized();
            if (qErr.W < 0f) qErr = new Godot.Quaternion(-qErr.X, -qErr.Y, -qErr.Z, -qErr.W);

            float sinH = MathF.Sqrt(qErr.X * qErr.X + qErr.Y * qErr.Y + qErr.Z * qErr.Z);
            var errAxisAngle = Godot.Vector3.Zero;
            if (sinH > 1e-5f)
            {
                float ang = 2f * MathF.Atan2(sinH, qErr.W);
                errAxisAngle = new Godot.Vector3(qErr.X / sinH * ang, qErr.Y / sinH * ang, qErr.Z / sinH * ang);
            }

            var relAngVel = inp.AngVelChild.ToGodot() - inp.AngVelParent.ToGodot();
            if (enableVelFf)
                relAngVel -= (qp * inp.DesiredAngVel.ToGodot()) * velFfGain;

            var torque = errAxisAngle * inp.Strength - relAngVel * inp.Damping;
            float tLen = torque.Length();
            if (tLen > maxTorqueNm && tLen > 1e-6f)
            {
                torque *= maxTorqueNm / tLen;
                tLen = maxTorqueNm;
            }

            outputs[j] = new AstraEuphoriaJointDriveOutput
            {
                QLocalActual = AstraEuphoriaQuat.FromGodot(qLocalActual),
                QTargetLocal = AstraEuphoriaQuat.FromGodot(qTargetLocal),
                ActualRad = AstraEuphoriaVec3.FromGodot(actRad),
                TorqueWorld = AstraEuphoriaVec3.FromGodot(torque),
                LimitProximity01 = limitProx,
                AppliedTorqueNm = tLen
            };
        }
        return true;
    }

    public static Godot.Quaternion ComposeSwingTwist(float lean1Rad, float lean2Rad, float twistRad)
    {
        float swingMag = MathF.Sqrt(lean1Rad * lean1Rad + lean2Rad * lean2Rad);
        var qSwing = swingMag > 1e-5f
            ? new Godot.Quaternion(new Godot.Vector3(lean1Rad / swingMag, 0f, lean2Rad / swingMag), swingMag)
            : Godot.Quaternion.Identity;
        var qTwist = new Godot.Quaternion(Godot.Vector3.Up, twistRad);
        return (qSwing * qTwist).Normalized();
    }

    public static Godot.Vector3 DecomposeSwingTwist(Godot.Quaternion qLocal)
    {
        var q = qLocal.Normalized();
        if (q.W < 0f) q = new Godot.Quaternion(-q.X, -q.Y, -q.Z, -q.W);
        float tl = MathF.Sqrt(q.Y * q.Y + q.W * q.W);
        var qTwist = tl > 1e-5f ? new Godot.Quaternion(0f, q.Y / tl, 0f, q.W / tl) : Godot.Quaternion.Identity;
        float twistY = 2f * MathF.Atan2(qTwist.Y, qTwist.W);
        var qSwing = (q * qTwist.Inverse()).Normalized();
        if (qSwing.W < 0f) qSwing = new Godot.Quaternion(-qSwing.X, -qSwing.Y, -qSwing.Z, -qSwing.W);
        float sinHalf = MathF.Sqrt(qSwing.X * qSwing.X + qSwing.Z * qSwing.Z);
        float l1 = 0f, l2 = 0f;
        if (sinHalf > 1e-5f)
        {
            float ang = 2f * MathF.Atan2(sinHalf, qSwing.W);
            l1 = (qSwing.X / sinHalf) * ang;
            l2 = (qSwing.Z / sinHalf) * ang;
        }
        return new Godot.Vector3(l1, l2, twistY);
    }

    private static float NormalizeAngle(float val, float mn, float mx)
    {
        float span = mx - mn;
        if (span < 0.0087266f) return 0f;
        float mid = 0.5f * (mn + mx);
        return Math.Clamp((val - mid) / (0.5f * span), -1f, 1f);
    }
}
