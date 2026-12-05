#nullable enable
using System;
using System.Collections.Generic;
using System.Numerics;

namespace Astra.Ai;

public sealed class AstraAiBlackboard
{
    private readonly Dictionary<string, float> _floats = new();
    private readonly Dictionary<string, bool> _bools = new();
    private readonly Dictionary<string, Vector3> _vec3s = new();
    private readonly Dictionary<string, long> _longs = new();

    public void SetFloat(string key, float value) => _floats[key] = value;
    public float GetFloat(string key, float fallback = 0f) => _floats.TryGetValue(key, out float v) ? v : fallback;

    public void SetBool(string key, bool value) => _bools[key] = value;
    public bool GetBool(string key, bool fallback = false) => _bools.TryGetValue(key, out bool v) ? v : fallback;

    public void SetVector3(string key, Vector3 value) => _vec3s[key] = value;
    public Vector3 GetVector3(string key, Vector3 fallback = default) => _vec3s.TryGetValue(key, out Vector3 v) ? v : fallback;

    public void SetLong(string key, long value) => _longs[key] = value;
    public long GetLong(string key, long fallback = 0L) => _longs.TryGetValue(key, out long v) ? v : fallback;
}

public enum AstraBtStatus
{
    Success = 0,
    Failure = 1,
    Running = 2,
}

public interface IAstraBtNode
{
    AstraBtStatus Tick(AstraAiBlackboard bb, float dt);
}

public sealed class AstraBtCondition : IAstraBtNode
{
    private readonly Func<AstraAiBlackboard, bool> _pred;
    public AstraBtCondition(Func<AstraAiBlackboard, bool> predicate) => _pred = predicate;
    public AstraBtStatus Tick(AstraAiBlackboard bb, float dt) => _pred(bb) ? AstraBtStatus.Success : AstraBtStatus.Failure;
}

public sealed class AstraBtAction : IAstraBtNode
{
    private readonly Func<AstraAiBlackboard, float, AstraBtStatus> _fn;
    public AstraBtAction(Func<AstraAiBlackboard, float, AstraBtStatus> action) => _fn = action;
    public AstraBtStatus Tick(AstraAiBlackboard bb, float dt) => _fn(bb, dt);
}

public sealed class AstraBtSequence : IAstraBtNode
{
    private readonly IAstraBtNode[] _children;
    public AstraBtSequence(params IAstraBtNode[] children) => _children = children;

    public AstraBtStatus Tick(AstraAiBlackboard bb, float dt)
    {
        for (int i = 0; i < _children.Length; i++)
        {
            var st = _children[i].Tick(bb, dt);
            if (st != AstraBtStatus.Success) return st;
        }
        return AstraBtStatus.Success;
    }
}

public sealed class AstraBtSelector : IAstraBtNode
{
    private readonly IAstraBtNode[] _children;
    public AstraBtSelector(params IAstraBtNode[] children) => _children = children;

    public AstraBtStatus Tick(AstraAiBlackboard bb, float dt)
    {
        for (int i = 0; i < _children.Length; i++)
        {
            var st = _children[i].Tick(bb, dt);
            if (st != AstraBtStatus.Failure) return st;
        }
        return AstraBtStatus.Failure;
    }
}

public sealed class AstraAiCollective : IDisposable
{
    private long _id;
    private bool _disposed;

    public long CollectiveId => _id;

    public AstraAiCollective(AstraAiCollectiveArchetype archetype, int maxAttackTokens = 2, float initialBiomass = 100f)
    {
        _id = AstraAiSystem.CreateCollective(archetype, maxAttackTokens, initialBiomass);
    }

    public bool TryAcquireToken() => !_disposed && AstraAiSystem.TryAcquireToken(_id);
    public void ReleaseToken() { if (!_disposed) AstraAiSystem.ReleaseToken(_id); }

    public void ReportStimulus(Vector3 targetPos, float alertBoost, float fearBoost = 0f)
    {
        if (!_disposed) AstraAiSystem.ReportStimulus(_id, targetPos, alertBoost, fearBoost);
    }

    public int TrySplit(float minBiomassPerSplit, int maxSubEntities)
        => _disposed ? 0 : AstraAiSystem.TrySplit(_id, minBiomassPerSplit, maxSubEntities);

    public int Merge(float absorbedBiomass = 0f)
        => _disposed ? 0 : AstraAiSystem.Merge(_id, absorbedBiomass);

    public bool TryGetState(out AstraAiCollectiveState state)
    {
        if (_disposed) { state = default; return false; }
        return AstraAiSystem.TryGetCollectiveState(_id, out state);
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        AstraAiSystem.DestroyCollective(_id);
        _id = 0;
    }
}

public static unsafe class AstraAiSystem
{
    private const float GoldenAngle = 2.3999632297f;
    private static readonly object LockObj = new();
    private static readonly Dictionary<long, AstraAiCollectiveState> ManagedCollectives = new();
    private static long _nextManagedId = 1;

    public static bool IsNativeAvailable => AstraAiAbi.IsAvailable;

    public static float EvaluateUtility(ReadOnlySpan<AstraAiUtilityInput> considerations)
    {
        if (considerations.IsEmpty) return 0f;
        if (AstraAiAbi.IsAvailable)
        {
            fixed (AstraAiUtilityInput* p = considerations)
            {
                return AstraAiAbi.EvaluateUtilityFn(p, considerations.Length);
            }
        }

        float wSum = 0f, wTotal = 0f;
        for (int i = 0; i < considerations.Length; i++)
        {
            ref readonly var c = ref considerations[i];
            float w = MathF.Max(0f, c.Weight);
            if (w <= 0f) continue;
            float x = Math.Clamp(c.Value01, 0f, 1f);
            float slope = c.Slope != 0f ? c.Slope : 1f;
            float y = (AstraAiUtilityCurve)c.CurveType switch
            {
                AstraAiUtilityCurve.Quadratic => MathF.Pow(Math.Clamp(x + c.Offset, 0f, 1f), MathF.Max(0.1f, slope)),
                AstraAiUtilityCurve.Logistic => 1f / (1f + MathF.Exp(-(x - (0.5f + c.Offset)) * Math.Clamp(slope * 6f, 0.5f, 20f))),
                AstraAiUtilityCurve.Inverse => 1f - Math.Clamp(x * slope + c.Offset, 0f, 1f),
                _ => Math.Clamp(x * slope + c.Offset, 0f, 1f),
            };
            wSum += Math.Clamp(y, 0f, 1f) * w;
            wTotal += w;
        }
        return wTotal > 1e-6f ? Math.Clamp(wSum / wTotal, 0f, 1f) : 0f;
    }

    public static AstraAiPerceptResult EvaluatePerception(in AstraAiSensorProfile sensor, ReadOnlySpan<AstraAiStimulus> stimuli)
    {
        if (AstraAiAbi.IsAvailable)
        {
            AstraAiPerceptResult res = default;
            fixed (AstraAiSensorProfile* ps = &sensor)
            fixed (AstraAiStimulus* pst = stimuli)
            {
                AstraAiAbi.EvaluatePerceptionFn(ps, pst, stimuli.Length, &res);
            }
            return res;
        }

        var result = default(AstraAiPerceptResult);
        if (stimuli.IsEmpty) return result;

        var fwd = new Vector3(sensor.FwdX, sensor.FwdY, sensor.FwdZ);
        fwd = fwd.LengthSquared() > 1e-8f ? Vector3.Normalize(fwd) : -Vector3.UnitZ;
        float maxRange = MathF.Max(0.1f, sensor.RangeM);
        float sens = MathF.Max(0.05f, sensor.Sensitivity);
        float bestTarget = 0f, bestHazard = 0f;

        for (int i = 0; i < stimuli.Length; i++)
        {
            ref readonly var st = ref stimuli[i];
            uint shared = sensor.SenseMask & st.SenseMask;
            if (shared == 0) continue;

            var delta = new Vector3(st.X - sensor.X, st.Y - sensor.Y, st.Z - sensor.Z);
            float dist = delta.Length();
            float effRange = maxRange + MathF.Max(0f, st.RadiusM);
            if (dist > effRange) continue;

            if (sensor.FovCos > -0.99f && dist > 1e-3f)
            {
                if (Vector3.Dot(delta / dist, fwd) < sensor.FovCos) continue;
            }

            float distFactor = 1f - Math.Clamp(dist / effRange, 0f, 1f);
            float conceal = (shared & (uint)AstraAiSenseMask.Visual) != 0 ? Math.Clamp(st.Concealment01, 0f, 1f) : 0f;
            float score = Math.Clamp(st.Intensity * distFactor * sens * (1f - conceal), 0f, 1f);
            if (score <= 0.001f) continue;

            result.DetectedMask |= shared;
            if (st.IsHazard != 0)
            {
                if (score > bestHazard)
                {
                    bestHazard = score;
                    result.HazardIntensity = score;
                    result.HazardX = st.X; result.HazardY = st.Y; result.HazardZ = st.Z;
                }
            }
            else if (score > bestTarget)
            {
                bestTarget = score;
                result.BestSourceId = st.SourceId;
                result.Awareness01 = score;
                result.TargetX = st.X; result.TargetY = st.Y; result.TargetZ = st.Z;
            }
        }
        return result;
    }

    public static int QueryEqs(in AstraAiEqsQuery query, Span<AstraAiEqsCandidate> outCandidates)
    {
        if (outCandidates.IsEmpty) return 0;
        if (AstraAiAbi.IsAvailable)
        {
            fixed (AstraAiEqsQuery* pq = &query)
            fixed (AstraAiEqsCandidate* po = outCandidates)
            {
                return AstraAiAbi.QueryEqsFn(pq, po, outCandidates.Length);
            }
        }

        int samples = Math.Clamp(query.RingSamples > 0 ? query.RingSamples : 16, 4, 64);
        float rMin = MathF.Max(0.5f, query.MinRadiusM);
        float rMax = MathF.Max(rMin + 0.5f, query.MaxRadiusM);
        float rMid = 0.5f * (rMin + rMax);

        var origin = new Vector3(query.OriginX, query.OriginY, query.OriginZ);
        var threat = new Vector3(query.ThreatX, query.ThreatY, query.ThreatZ);
        var hazard = new Vector3(query.HazardX, query.HazardY, query.HazardZ);
        var away = origin - threat;
        away = away.LengthSquared() > 1e-6f ? Vector3.Normalize(away) : Vector3.UnitZ;

        var list = new List<AstraAiEqsCandidate>(samples);
        for (int i = 0; i < samples; i++)
        {
            float rad = (i % 2 == 0) ? rMax : rMid;
            Vector3 c = origin;
            if (query.Is3dSpherical != 0)
            {
                float yUnit = 1f - (2f * (i + 0.5f) / samples);
                float rXy = MathF.Sqrt(MathF.Max(0f, 1f - yUnit * yUnit));
                float theta = GoldenAngle * i;
                c += new Vector3(MathF.Cos(theta) * rXy * rad, yUnit * rad, MathF.Sin(theta) * rXy * rad);
            }
            else
            {
                float ang = (2f * MathF.PI * i) / samples;
                c += new Vector3(MathF.Cos(ang) * rad, 0f, MathF.Sin(ang) * rad);
            }

            var dt = c - threat;
            float dThreat = dt.Length();
            float distScore = 1f - Math.Clamp(MathF.Abs(dThreat - query.PreferredDistM) / MathF.Max(1f, rMax), 0f, 1f);
            Vector3 dir = dThreat > 1e-4f ? dt / dThreat : Vector3.UnitZ;
            float alignAway = Vector3.Dot(dir, away);
            float flankScore = 1f - MathF.Abs(alignAway);
            float coverScore = 0.5f * (alignAway + 1f);
            float hazardScore = Math.Clamp((c - hazard).Length() / MathF.Max(1f, rMax), 0f, 1f);

            float total = distScore
                + flankScore * MathF.Max(0f, query.FlankWeight)
                + coverScore * MathF.Max(0f, query.CoverAwayWeight)
                + hazardScore * MathF.Max(0f, query.HazardAvoidWeight);
            list.Add(new AstraAiEqsCandidate { X = c.X, Y = c.Y, Z = c.Z, Score = total });
        }
        list.Sort((a, b) => b.Score.CompareTo(a.Score));
        int n = Math.Min(outCandidates.Length, list.Count);
        for (int i = 0; i < n; i++) outCandidates[i] = list[i];
        return n;
    }

    public static AstraAiLodTier ComputeLodTier(float distToPlayerM, float fullRadiusM = 45f, float midRadiusM = 140f, float farRadiusM = 350f)
    {
        if (AstraAiAbi.IsAvailable)
            return (AstraAiLodTier)AstraAiAbi.ComputeLodTierFn(distToPlayerM, fullRadiusM, midRadiusM, farRadiusM);

        if (distToPlayerM <= fullRadiusM) return AstraAiLodTier.Full60Hz;
        if (distToPlayerM <= midRadiusM) return AstraAiLodTier.Mid15Hz;
        if (distToPlayerM <= farRadiusM) return AstraAiLodTier.Far2Hz;
        return AstraAiLodTier.Virtualized;
    }

    public static long CreateCollective(AstraAiCollectiveArchetype archetype, int maxAttackTokens = 2, float initialBiomass = 100f)
    {
        if (AstraAiAbi.IsAvailable)
            return AstraAiAbi.CreateCollectiveFn((int)archetype, maxAttackTokens, initialBiomass);

        lock (LockObj)
        {
            long id = _nextManagedId++;
            ManagedCollectives[id] = new AstraAiCollectiveState
            {
                CollectiveId = id,
                Archetype = (int)archetype,
                MemberCount = 1,
                MaxAttackTokens = Math.Max(1, maxAttackTokens),
                TotalBiomass = MathF.Max(1f, initialBiomass),
                SubEntityCount = 1,
            };
            return id;
        }
    }

    public static void DestroyCollective(long id)
    {
        if (AstraAiAbi.IsAvailable) { AstraAiAbi.DestroyCollectiveFn(id); return; }
        lock (LockObj) { ManagedCollectives.Remove(id); }
    }

    public static void ClearCollectives()
    {
        if (AstraAiAbi.IsAvailable) { AstraAiAbi.ClearCollectivesFn(); return; }
        lock (LockObj) { ManagedCollectives.Clear(); }
    }

    public static bool TryAcquireToken(long id)
    {
        if (AstraAiAbi.IsAvailable) return AstraAiAbi.TryAcquireTokenFn(id) != 0;
        lock (LockObj)
        {
            if (!ManagedCollectives.TryGetValue(id, out var st) || st.ActiveAttackTokens >= st.MaxAttackTokens) return false;
            st.ActiveAttackTokens++;
            ManagedCollectives[id] = st;
            return true;
        }
    }

    public static void ReleaseToken(long id)
    {
        if (AstraAiAbi.IsAvailable) { AstraAiAbi.ReleaseTokenFn(id); return; }
        lock (LockObj)
        {
            if (!ManagedCollectives.TryGetValue(id, out var st) || st.ActiveAttackTokens <= 0) return;
            st.ActiveAttackTokens--;
            ManagedCollectives[id] = st;
        }
    }

    public static void ReportStimulus(long id, Vector3 targetPos, float alertBoost, float fearBoost = 0f)
    {
        if (AstraAiAbi.IsAvailable) { AstraAiAbi.ReportStimulusFn(id, targetPos.X, targetPos.Y, targetPos.Z, alertBoost, fearBoost); return; }
        lock (LockObj)
        {
            if (!ManagedCollectives.TryGetValue(id, out var st)) return;
            st.SharedTargetX = targetPos.X; st.SharedTargetY = targetPos.Y; st.SharedTargetZ = targetPos.Z;
            st.AlertLevel01 = Math.Clamp(st.AlertLevel01 + alertBoost, 0f, 1f);
            st.FearContagion01 = Math.Clamp(st.FearContagion01 + fearBoost, 0f, 1f);
            ManagedCollectives[id] = st;
        }
    }

    public static int TrySplit(long id, float minBiomassPerSplit, int maxSubEntities)
    {
        if (AstraAiAbi.IsAvailable) return AstraAiAbi.TrySplitFn(id, minBiomassPerSplit, maxSubEntities);
        lock (LockObj)
        {
            if (!ManagedCollectives.TryGetValue(id, out var st)) return 0;
            int next = st.SubEntityCount + 1;
            if (next > Math.Max(1, maxSubEntities)) return 0;
            if (st.TotalBiomass / next < MathF.Max(0.1f, minBiomassPerSplit)) return 0;
            st.SubEntityCount = next;
            st.MemberCount = Math.Max(st.MemberCount, st.SubEntityCount);
            ManagedCollectives[id] = st;
            return st.SubEntityCount;
        }
    }

    public static int Merge(long id, float absorbedBiomass = 0f)
    {
        if (AstraAiAbi.IsAvailable) return AstraAiAbi.MergeFn(id, absorbedBiomass);
        lock (LockObj)
        {
            if (!ManagedCollectives.TryGetValue(id, out var st)) return 0;
            if (st.SubEntityCount > 1) st.SubEntityCount--;
            st.TotalBiomass = MathF.Max(0f, st.TotalBiomass + MathF.Max(0f, absorbedBiomass));
            st.MemberCount = Math.Max(1, st.SubEntityCount);
            ManagedCollectives[id] = st;
            return st.SubEntityCount;
        }
    }

    public static bool TryGetCollectiveState(long id, out AstraAiCollectiveState state)
    {
        if (AstraAiAbi.IsAvailable)
        {
            AstraAiCollectiveState s = default;
            int ok = AstraAiAbi.GetStateFn(id, &s);
            state = s;
            return ok != 0;
        }
        lock (LockObj)
        {
            return ManagedCollectives.TryGetValue(id, out state);
        }
    }
}
