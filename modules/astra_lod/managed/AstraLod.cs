#nullable enable
using System;
using System.Numerics;

namespace Astra.Lod;

public static unsafe class AstraLodRuntime
{
    public static bool IsNativeAvailable => AstraLodAbi.IsAvailable;

    /// <summary>True when the host exports the parallel impostor and LOD functions.</summary>
    public static bool IsParallelNativeAvailable => AstraLodAbi.IsParallelAvailable;

    public static int EvaluateBatch(
        ReadOnlySpan<AstraLodEvalInput> inputs,
        Span<AstraLodEvalOutput> outputs,
        in AstraLodEvalParams evalParams)
    {
        int count = Math.Min(inputs.Length, outputs.Length);
        if (count <= 0) return 0;

        if (AstraLodAbi.IsAvailable)
        {
            fixed (AstraLodEvalInput* pIn = inputs)
            fixed (AstraLodEvalOutput* pOut = outputs)
            fixed (AstraLodEvalParams* pP = &evalParams)
            {
                return AstraLodAbi.EvaluateBatchFn(pIn, pOut, count, pP);
            }
        }

        // Managed fallback for standalone unit tests without native engine host
        float vpH = MathF.Max(1f, evalParams.ViewportHeightPx);
        float tanHalf = MathF.Max(0.05f, evalParams.TanHalfFov);
        float bias = Math.Clamp(evalParams.LodBiasScale, 0.25f, 3f);
        float hyst = Math.Clamp(evalParams.HysteresisRatio, 0f, 0.45f);
        float projScale = (vpH / (2f * tanHalf)) * bias;

        int churn = 0;
        for (int i = 0; i < count; i++)
        {
            ref readonly var inp = ref inputs[i];
            ref var outp = ref outputs[i];
            if (inp.Enabled == 0)
            {
                outp.NewTier = inp.CurrentTier;
                outp.DistanceSq = 0f;
                outp.ScreenSizePx = 0f;
                outp.Changed = 0;
                continue;
            }
            float dx = inp.PosX - evalParams.CamX;
            float dy = inp.PosY - evalParams.CamY;
            float dz = inp.PosZ - evalParams.CamZ;
            float d2 = dx * dx + dy * dy + dz * dz;
            float dist = MathF.Max(0.25f, MathF.Sqrt(d2));
            float px = (MathF.Max(0.05f, inp.Radius) * 2f * projScale) / dist;
            int cur = Math.Clamp(inp.CurrentTier, 0, 4);
            int next = px >= evalParams.Tier0Px ? 0
                : px >= evalParams.Tier1Px ? 1
                : px >= evalParams.Tier2Px ? 2
                : px >= evalParams.Tier3Px ? 3 : 4;
            if (next != cur && hyst > 0.001f)
            {
                float thresh = next < cur
                    ? (next == 0 ? evalParams.Tier0Px : next == 1 ? evalParams.Tier1Px : next == 2 ? evalParams.Tier2Px : evalParams.Tier3Px) * (1f + hyst)
                    : (cur == 0 ? evalParams.Tier0Px : cur == 1 ? evalParams.Tier1Px : cur == 2 ? evalParams.Tier2Px : evalParams.Tier3Px) * (1f - hyst);
                if ((next < cur && px < thresh) || (next > cur && px > thresh))
                {
                    next = cur;
                }
            }
            outp.NewTier = next;
            outp.DistanceSq = d2;
            outp.ScreenSizePx = px;
            outp.Changed = (byte)(next != cur ? 1 : 0);
            if (outp.Changed != 0) churn++;
        }
        return churn;
    }

    /// <summary>
    /// Screen-size LOD evaluation with the same result as <see cref="EvaluateBatch"/>. A host with the
    /// parallel entry point splits large batches over its worker pool; anything else runs the serial path.
    /// </summary>
    public static int EvaluateBatchParallel(
        ReadOnlySpan<AstraLodEvalInput> inputs,
        Span<AstraLodEvalOutput> outputs,
        in AstraLodEvalParams evalParams)
    {
        int count = Math.Min(inputs.Length, outputs.Length);
        if (count <= 0 || !AstraLodAbi.IsParallelAvailable)
        {
            return EvaluateBatch(inputs, outputs, evalParams);
        }

        fixed (AstraLodEvalInput* pIn = inputs)
        fixed (AstraLodEvalOutput* pOut = outputs)
        fixed (AstraLodEvalParams* pP = &evalParams)
        {
            return AstraLodAbi.EvaluateBatchParallelFn(pIn, pOut, count, pP);
        }
    }

    public static void StepBudget(ref AstraLodBudgetState state, in AstraLodBudgetParams budgetParams)
    {
        if (AstraLodAbi.IsAvailable)
        {
            fixed (AstraLodBudgetState* pS = &state)
            fixed (AstraLodBudgetParams* pP = &budgetParams)
            {
                AstraLodAbi.BudgetStepFn(pS, pP);
            }
            return;
        }

        if (budgetParams.Dt <= 0f) return;
        float targetFps = Math.Clamp(budgetParams.TargetFps, 30f, 240f);
        state.TargetMs = 1000f / targetFps;
        float alpha = Math.Clamp(budgetParams.Dt * 6f, 0.02f, 0.35f);
        state.SmoothedMs += (budgetParams.MeasuredMs - state.SmoothedMs) * alpha;
        if (budgetParams.EnableScaler == 0)
        {
            state.LodBiasScale = 1f;
            state.ShadowCascadeInterval = 4;
            state.DynamicRenderScale = budgetParams.MaxRenderScale;
            return;
        }
        float upper = state.TargetMs * 1.06f;
        float lower = state.TargetMs * 0.86f;
        if (state.SmoothedMs > upper)
        {
            float pressure = Math.Clamp((state.SmoothedMs - upper) / state.TargetMs, 0.2f, 2f);
            state.LodBiasScale -= budgetParams.ScaleDownRate * pressure * budgetParams.Dt;
        }
        else if (state.SmoothedMs < lower)
        {
            state.LodBiasScale += budgetParams.ScaleUpRate * budgetParams.Dt;
        }
        state.LodBiasScale = Math.Clamp(state.LodBiasScale, budgetParams.MinBias, budgetParams.MaxBias);
        state.ShadowCascadeInterval = state.LodBiasScale < 0.72f ? 8 : (state.LodBiasScale < 0.90f ? 6 : 4);
        float denom = MathF.Max(0.05f, 1f - budgetParams.MinBias);
        float t = Math.Clamp((state.LodBiasScale - budgetParams.MinBias) / denom, 0f, 1f);
        state.DynamicRenderScale = MathF.Round(budgetParams.MinRenderScale + (budgetParams.MaxRenderScale - budgetParams.MinRenderScale) * t, 2);
    }

    public static int PackImpostors(
        ReadOnlySpan<AstraImpostorPackInput> inputs,
        in AstraImpostorPackParams packParams,
        Span<float> outBuffer,
        int maxInstances)
    {
        if (inputs.IsEmpty || maxInstances <= 0 || outBuffer.Length < maxInstances * 16) return 0;

        if (AstraLodAbi.IsAvailable)
        {
            fixed (AstraImpostorPackInput* pIn = inputs)
            fixed (AstraImpostorPackParams* pP = &packParams)
            fixed (float* pOut = outBuffer)
            {
                return AstraLodAbi.PackImpostorsFn(pIn, inputs.Length, pP, pOut, maxInstances);
            }
        }

        // Managed fallback
        Matrix4x4 toLocal = new(
            packParams.ToLocalM44[0], packParams.ToLocalM44[1], packParams.ToLocalM44[2], packParams.ToLocalM44[3],
            packParams.ToLocalM44[4], packParams.ToLocalM44[5], packParams.ToLocalM44[6], packParams.ToLocalM44[7],
            packParams.ToLocalM44[8], packParams.ToLocalM44[9], packParams.ToLocalM44[10], packParams.ToLocalM44[11],
            packParams.ToLocalM44[12], packParams.ToLocalM44[13], packParams.ToLocalM44[14], packParams.ToLocalM44[15]);
        int angles = Math.Max(1, packParams.Angles);
        int written = 0;
        for (int idx = 0; idx < inputs.Length && written < maxInstances; idx++)
        {
            ref readonly var inp = ref inputs[idx];
            if (inp.Eligible == 0) continue;
            float dur = MathF.Max(0.05f, inp.ClipDuration);
            float cyc = inp.AnimTime / dur;
            float phase = cyc - MathF.Floor(cyc);
            Vector3 pos = new(inp.PosX, inp.PosY, inp.PosZ);
            float yaw = 0f;
            float r = phase, g = inp.RowIndex, b = inp.Yaw, a = 0f;
            if (packParams.CrowdMode != 0)
            {
                pos.Y += packParams.PivotOffsetY;
                Vector3 look = new Vector3(packParams.CamX, packParams.CamY, packParams.CamZ) - pos;
                float horiz = MathF.Sqrt(look.X * look.X + look.Z * look.Z);
                yaw = MathF.Atan2(look.X, look.Z);
                float turns = (yaw - inp.Yaw) / MathF.Tau;
                float exactAngle = (turns - MathF.Floor(turns)) * angles;
                int band = Math.Min(angles - 1, (int)exactAngle);
                float blend = Math.Clamp(exactAngle - band, 0f, 0.99f);
                int elev = packParams.Elevations > 1 && MathF.Atan2(look.Y, horiz) >= packParams.PitchThreshold ? 1 : 0;
                float dist = MathF.Sqrt(MathF.Max(0f, inp.DistanceSq));
                float fade = packParams.FadeWidth > 0f
                    ? Math.Clamp(MathF.Min(dist - packParams.NearDistance, packParams.FarDistance - dist) / packParams.FadeWidth, 0.0625f, 1f)
                    : 1f;
                int tint = (int)(MathF.Abs(pos.X * 5.3f + pos.Z * 11.7f) % 8f);
                r = band + elev * 16 + inp.RowIndex * 64;
                g = phase;
                b = fade;
                a = tint + blend;
            }
            Matrix4x4 m = Matrix4x4.CreateRotationY(yaw);
            m.Translation = pos;
            Matrix4x4 local = m * toLocal;
            int o = written * 16;
            outBuffer[o + 0] = local.M11; outBuffer[o + 1] = local.M21; outBuffer[o + 2] = local.M31; outBuffer[o + 3] = local.M41;
            outBuffer[o + 4] = local.M12; outBuffer[o + 5] = local.M22; outBuffer[o + 6] = local.M32; outBuffer[o + 7] = local.M42;
            outBuffer[o + 8] = local.M13; outBuffer[o + 9] = local.M23; outBuffer[o + 10] = local.M33; outBuffer[o + 11] = local.M43;
            outBuffer[o + 12] = r; outBuffer[o + 13] = g; outBuffer[o + 14] = b; outBuffer[o + 15] = a;
            written++;
        }
        return written;
    }

    /// <summary>
    /// Impostor packing with the same output, in the same order, as <see cref="PackImpostors"/>. A host
    /// with the parallel entry point splits large batches over its worker pool; anything else runs the
    /// serial path.
    /// </summary>
    public static int PackImpostorsParallel(
        ReadOnlySpan<AstraImpostorPackInput> inputs,
        in AstraImpostorPackParams packParams,
        Span<float> outBuffer,
        int maxInstances)
    {
        if (inputs.IsEmpty || maxInstances <= 0 || outBuffer.Length < maxInstances * 16 || !AstraLodAbi.IsParallelAvailable)
        {
            return PackImpostors(inputs, packParams, outBuffer, maxInstances);
        }

        fixed (AstraImpostorPackInput* pIn = inputs)
        fixed (AstraImpostorPackParams* pP = &packParams)
        fixed (float* pOut = outBuffer)
        {
            return AstraLodAbi.PackImpostorsParallelFn(pIn, inputs.Length, pP, pOut, maxInstances);
        }
    }
}

public sealed unsafe class AstraTerrainHeightCache : IDisposable
{
    private long _nativeId;
    public long NativeId => _nativeId;

    public AstraTerrainHeightCache(float tileSizeMeters = 128f)
    {
        if (AstraLodAbi.IsAvailable)
        {
            _nativeId = AstraLodAbi.TerrainCreateCacheFn(tileSizeMeters);
        }
    }

    public void SetTile(int tileX, int tileZ, int resolution, ReadOnlySpan<float> heights)
    {
        if (_nativeId == 0 || heights.Length < resolution * resolution) return;
        fixed (float* pH = heights)
        {
            AstraLodAbi.TerrainSetTileFn(_nativeId, tileX, tileZ, resolution, pH);
        }
    }

    public void RemoveTile(int tileX, int tileZ)
    {
        if (_nativeId != 0) AstraLodAbi.TerrainRemoveTileFn(_nativeId, tileX, tileZ);
    }

    public void Clear()
    {
        if (_nativeId != 0) AstraLodAbi.TerrainClearCacheFn(_nativeId);
    }

    public bool TrySample(float worldX, float worldZ, out float groundY, out Vector3 normal)
    {
        groundY = 0f;
        normal = Vector3.UnitY;
        if (_nativeId == 0) return false;
        float y = 0f, nx = 0f, ny = 1f, nz = 0f;
        int ok = AstraLodAbi.TerrainSampleFn(_nativeId, worldX, worldZ, &y, &nx, &ny, &nz);
        if (ok == 0) return false;
        groundY = y;
        normal = new Vector3(nx, ny, nz);
        return true;
    }

    public int SnapBatch(ReadOnlySpan<AstraGroundSnapInput> inputs, Span<AstraGroundSnapOutput> outputs)
    {
        int count = Math.Min(inputs.Length, outputs.Length);
        if (_nativeId == 0 || count <= 0) return 0;
        fixed (AstraGroundSnapInput* pIn = inputs)
        fixed (AstraGroundSnapOutput* pOut = outputs)
        {
            return AstraLodAbi.GroundSnapBatchFn(_nativeId, pIn, pOut, count);
        }
    }

    public void Dispose()
    {
        if (_nativeId != 0 && AstraLodAbi.IsAvailable)
        {
            AstraLodAbi.TerrainDestroyCacheFn(_nativeId);
            _nativeId = 0;
        }
    }
}

public sealed unsafe class AstraFoliageConcealmentGrid : IDisposable
{
    private long _nativeId;

    public AstraFoliageConcealmentGrid(float cellSizeMeters = 16f)
    {
        if (AstraLodAbi.IsAvailable)
        {
            _nativeId = AstraLodAbi.FoliageCreateGridFn(cellSizeMeters);
        }
    }

    public void Clear()
    {
        if (_nativeId != 0) AstraLodAbi.FoliageClearGridFn(_nativeId);
    }

    public void Insert(float worldX, float worldZ, float radius, float concealment)
    {
        if (_nativeId != 0) AstraLodAbi.FoliageInsertFn(_nativeId, worldX, worldZ, radius, concealment);
    }

    public float SampleConcealment(float worldX, float worldZ, float maxConcealment = 1f)
    {
        return _nativeId != 0 ? AstraLodAbi.FoliageSampleConcealmentFn(_nativeId, worldX, worldZ, maxConcealment) : 0f;
    }

    public void Dispose()
    {
        if (_nativeId != 0 && AstraLodAbi.IsAvailable)
        {
            AstraLodAbi.FoliageDestroyGridFn(_nativeId);
            _nativeId = 0;
        }
    }
}
