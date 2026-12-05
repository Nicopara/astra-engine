using System;
using System.Numerics;
using Astra.Ai;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

AstraAiSystem.ClearCollectives();

// 1. Utility AI response curves (animal hunger vs fear drives)
Span<AstraAiUtilityInput> hungerDrive = stackalloc AstraAiUtilityInput[2]
{
    new AstraAiUtilityInput { Value01 = 0.85f, Weight = 1.0f, Slope = 1.2f, CurveType = (int)AstraAiUtilityCurve.Logistic },
    new AstraAiUtilityInput { Value01 = 0.10f, Weight = 0.5f, Slope = 1.0f, CurveType = (int)AstraAiUtilityCurve.Inverse },
};
float hungerScore = AstraAiSystem.EvaluateUtility(hungerDrive);
Assert(hungerScore > 0.7f, $"Expected high hunger utility > 0.7, got {hungerScore}");

// 2. Multi-modality perception (alien 360 thermal/seismic + Blob elemental fire hazard + concealment)
var alienSensor = new AstraAiSensorProfile
{
    X = 0, Y = 0, Z = 0,
    FwdX = 0, FwdY = 0, FwdZ = -1,
    SenseMask = (uint)(AstraAiSenseMask.Thermal | AstraAiSenseMask.Seismic | AstraAiSenseMask.Elemental),
    RangeM = 30f,
    FovCos = -1.0f, // 360-degree omnidirectional
    Sensitivity = 1.0f,
};
Span<AstraAiStimulus> stimuli = stackalloc AstraAiStimulus[2]
{
    new AstraAiStimulus { SourceId = 101, SenseMask = (uint)(AstraAiSenseMask.Visual | AstraAiSenseMask.Thermal), X = 0, Y = 0, Z = 10, Intensity = 1.0f, Concealment01 = 0.9f, IsHazard = 0 },
    new AstraAiStimulus { SourceId = 202, SenseMask = (uint)AstraAiSenseMask.Elemental, X = 4, Y = 0, Z = 0, Intensity = 1.0f, IsHazard = 1 },
};
var percept = AstraAiSystem.EvaluatePerception(in alienSensor, stimuli);
Assert(percept.BestSourceId == 101 && percept.Awareness01 > 0.5f, $"Expected thermal detection behind foliage, got id={percept.BestSourceId}, aware={percept.Awareness01}");
Assert(percept.HazardIntensity > 0.5f && MathF.Abs(percept.HazardX - 4f) < 0.01f, $"Expected elemental fire hazard detection, got {percept.HazardIntensity}");

// 3. 3D spherical hazard-aware EQS query (avoiding fire hazard at +X)
var eqsQ = new AstraAiEqsQuery
{
    OriginX = 0, OriginY = 0, OriginZ = 0,
    ThreatX = 0, ThreatY = 0, ThreatZ = 15,
    HazardX = 8, HazardY = 0, HazardZ = 0,
    MinRadiusM = 4, MaxRadiusM = 10, PreferredDistM = 10,
    FlankWeight = 1.0f, CoverAwayWeight = 0.5f, HazardAvoidWeight = 2.0f,
    Is3dSpherical = 1, RingSamples = 24,
};
Span<AstraAiEqsCandidate> cands = stackalloc AstraAiEqsCandidate[4];
int nCands = AstraAiSystem.QueryEqs(in eqsQ, cands);
Assert(nCands > 0 && cands[0].X < 2.0f, $"Expected best 3D EQS candidate away from +X hazard, got ({cands[0].X},{cands[0].Y},{cands[0].Z})");

// 4. HL3-Blob HiveSuperorganism Split/Merge + TacticalSquad tokens + 4-Tier LOD + Behavior Tree
using (var blob = new AstraAiCollective(AstraAiCollectiveArchetype.HiveSuperorganism, maxAttackTokens: 2, initialBiomass: 120f))
{
    Assert(blob.TryAcquireToken(), "Acquire token 1");
    Assert(blob.TryAcquireToken(), "Acquire token 2");
    Assert(!blob.TryAcquireToken(), "Token 3 should be denied");
    blob.ReleaseToken();
    Assert(blob.TryAcquireToken(), "Acquire token after release");

    blob.ReportStimulus(new Vector3(5, 0, 5), alertBoost: 0.8f, fearBoost: 0.4f);
    int split2 = blob.TrySplit(minBiomassPerSplit: 40f, maxSubEntities: 3);
    int split3 = blob.TrySplit(minBiomassPerSplit: 40f, maxSubEntities: 3);
    int split4 = blob.TrySplit(minBiomassPerSplit: 40f, maxSubEntities: 3);
    Assert(split2 == 2 && split3 == 3 && split4 == 0, $"Expected split 2, 3, 0; got {split2}, {split3}, {split4}");

    int merged = blob.Merge(absorbedBiomass: 30f);
    Assert(merged == 2 && blob.TryGetState(out var st) && MathF.Abs(st.TotalBiomass - 150f) < 0.1f, "Expected merge biomass 150");
}

Assert(AstraAiSystem.ComputeLodTier(20f) == AstraAiLodTier.Full60Hz, "LOD 0");
Assert(AstraAiSystem.ComputeLodTier(100f) == AstraAiLodTier.Mid15Hz, "LOD 1");
Assert(AstraAiSystem.ComputeLodTier(250f) == AstraAiLodTier.Far2Hz, "LOD 2");
Assert(AstraAiSystem.ComputeLodTier(500f) == AstraAiLodTier.Virtualized, "LOD 3");

var bb = new AstraAiBlackboard();
bb.SetBool("hasFireHazard", true);
var bt = new AstraBtSelector(
    new AstraBtSequence(
        new AstraBtCondition(b => b.GetBool("hasFireHazard")),
        new AstraBtAction((b, _) => { b.SetBool("recoiled", true); return AstraBtStatus.Success; })),
    new AstraBtAction((b, _) => { b.SetBool("chased", true); return AstraBtStatus.Success; })
);
Assert(bt.Tick(bb, 0.016f) == AstraBtStatus.Success && bb.GetBool("recoiled") && !bb.GetBool("chased"), "BT recoil branch");

Console.WriteLine("PASS: AstraAiTests (Utility AI, Multi-Sense Perception, 3D Hazard EQS, HL3-Blob Split/Merge, 4-Tier LOD, Behavior Tree)");
