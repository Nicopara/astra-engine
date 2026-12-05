using System;
using Astra.Net;
using Godot;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new Exception("ASSERT FAILED: " + msg);
}

// 1. BitStream & Smallest-Three Quaternion Round-Trip
{
    Span<byte> buf = stackalloc byte[128];
    var w = new NetBitWriter(buf);
    w.WriteBool(true);
    w.WriteInt(-17, -100, 100);
    w.WriteQuantizedFloat(12.34f, 0f, 100f, 14);
    var v = new Vector3(123.5f, -42.25f, 999.1f);
    w.WriteVector3(v);
    var q = new Quaternion(new Vector3(0.3f, 0.8f, -0.5f).Normalized(), 1.17f);
    w.WriteQuaternion(q);

    var r = new NetBitReader(buf.Slice(0, w.BytesWritten));
    Assert(r.ReadBool() == true, "bool roundtrip");
    Assert(r.ReadInt(-100, 100) == -17, "int roundtrip");
    Assert(MathF.Abs(r.ReadQuantizedFloat(0f, 100f, 14) - 12.34f) < 0.02f, "float roundtrip");
    Vector3 vOut = r.ReadVector3();
    Assert((vOut - v).Length() < 0.1f, "Vector3 roundtrip");
    Quaternion qOut = r.ReadQuaternion();
    Assert(MathF.Abs(q.Dot(qOut)) > 0.9999f, "Quaternion smallest-three dot > 0.9999");
}

// 2. XOR-RLE Delta Compression (>80% reduction on 4 KB sparse ECS snapshot)
{
    byte[] baseline = new byte[4096];
    byte[] current = new byte[4096];
    for (int i = 0; i < baseline.Length; i++)
    {
        baseline[i] = (byte)((i * 31) & 0xFF);
        current[i] = baseline[i];
    }
    // Mutate ~5% of bytes
    for (int i = 64; i < 264; i++)
    {
        current[i] ^= 0x5A;
    }

    byte[] delta = new byte[8192];
    int encLen = NetDeltaCodec.Encode(baseline, current, delta);
    Assert(encLen > 0 && encLen < 800, $"Expected >80% compression (<800 bytes), got {encLen}");

    byte[] decoded = new byte[4096];
    int decLen = NetDeltaCodec.Decode(baseline, delta.AsSpan(0, encLen), decoded);
    Assert(decLen == 4096, $"Decoded len {decLen} != 4096");
    for (int i = 0; i < 4096; i++)
    {
        Assert(decoded[i] == current[i], $"Mismatch at byte {i}");
    }
}

// 3. SnapshotBaselineRing Ack & Eviction
{
    var ring = new SnapshotBaselineRing(8);
    ring.Store(10, new byte[] { 1, 2, 3 });
    ring.Store(11, new byte[] { 4, 5, 6 });
    ring.Store(12, new byte[] { 7, 8, 9 });
    ring.Acknowledge(11);
    Assert(ring.LastAckedTick == 11, "LastAckedTick == 11");
    Assert(!ring.TryGet(10, out _), "Tick 10 evicted");
    Assert(ring.TryGet(11, out var d11) && d11[0] == 4, "Tick 11 retained");
    Assert(ring.TryGet(12, out var d12) && d12[0] == 7, "Tick 12 retained");
}

// 4. NetSimulator Latency + Loss Bounds
{
    using var sim = new NetSimulator(42u);
    sim.Configure(new NetSimProfile(50f, 5f, 10f));
    int sent = 0, enqueued = 0;
    Span<byte> pkt = stackalloc byte[8];
    for (int i = 0; i < 200; i++)
    {
        pkt[0] = (byte)i;
        sent++;
        if (sim.Enqueue(i * 10.0, 1, pkt)) enqueued++;
    }
    Assert(enqueued > 150 && enqueued < 200, $"Expected ~10% packet loss, got {enqueued}/{sent}");

    Span<byte> recvBuf = stackalloc byte[64];
    int received = 0;
    while (sim.Poll(5000.0, out byte ch, recvBuf) > 0)
    {
        Assert(ch == 1, "Channel preserved");
        received++;
    }
    Assert(received == enqueued, $"All enqueued packets delivered ({received} == {enqueued})");
}

Console.WriteLine("AstraNetTests: ALL PASSED");

// 5. Roslyn [NetComponent] Source Generator Round-Trip
{
    var src = new TestTransformNet
    {
        Active = true,
        Team = 2,
        Health = 87.5f,
        Pos = new Vector3(10f, 20f, -5f),
        Rot = new Quaternion(Vector3.Up, 0.75f),
    };
    Span<byte> buf = stackalloc byte[64];
    var w = new NetBitWriter(buf);
    src.NetWrite(ref w);

    var r = new NetBitReader(buf.Slice(0, w.BytesWritten));
    var dst = TestTransformNet.NetRead(ref r);
    Assert(TestTransformNet.NetTypeId == 101, "NetTypeId == 101");
    Assert(dst.Active && dst.Team == 2, "bool/byte generated");
    Assert(MathF.Abs(dst.Health - 87.5f) < 0.05f, "quantized float generated");
    Assert((dst.Pos - src.Pos).Length() < 0.1f, "Vector3 generated");
    Assert(MathF.Abs(dst.Rot.Dot(src.Rot)) > 0.9999f, "Quaternion generated");
}

// 6. ClientPredictionBuffer Reconciliation & Replay
{
    var pred = new ClientPredictionBuffer<float, float>();
    float pos = 0f;
    for (uint t = 1; t <= 4; t++)
    {
        pos += 1.0f;
        pred.Record(t, 1.0f, pos);
    }
    // Server says at tick 2 authoritative pos was 2.5 (mismatch -> replay ticks 3,4 => 4.5)
    float reconciled = pred.Reconcile(
        2,
        2.5f,
        (p, a) => MathF.Abs(p - a) > 0.01f,
        (s, inp) => s + inp);
    Assert(MathF.Abs(reconciled - 4.5f) < 0.001f, $"Expected 4.5, got {reconciled}");
    Assert(pred.PendingCount == 2, "2 unacked inputs remain");
}

// 7. SnapshotInterpolator Smooth Midpoint
{
    var interp = new SnapshotInterpolator { InterpolationDelaySec = 0.10 };
    interp.Push(1.0, new Vector3(0, 0, 0), Quaternion.Identity);
    interp.Push(1.2, new Vector3(10, 0, 0), Quaternion.Identity);
    Assert(interp.Sample(1.20, out Vector3 p, out _), "Sample valid"); // renderTime = 1.10 -> midpoint (5,0,0)
    Assert(MathF.Abs(p.X - 5.0f) < 0.01f, $"Expected midpoint 5.0, got {p.X}");
}

// 8. TieredInterestFilter Cadence & Radius Culling
{
    Assert(TieredInterestFilter.ShouldSync(1, NetSignificanceTier.T0Hero, 10f, 100f), "T0 every tick");
    Assert(!TieredInterestFilter.ShouldSync(1, NetSignificanceTier.T1Gpu, 10f, 100f), "T1 odd tick skipped");
    Assert(TieredInterestFilter.ShouldSync(2, NetSignificanceTier.T1Gpu, 10f, 100f), "T1 even tick synced");
    Assert(!TieredInterestFilter.ShouldSync(12, NetSignificanceTier.T3Impostor, 150f, 100f), "Radius culled");
    Assert(!TieredInterestFilter.ShouldSync(12, NetSignificanceTier.T4Culled, 10f, 100f), "T4 never synced");
}

Console.WriteLine("AstraNetTests Phase 2: ALL PASSED");

[NetComponent(101)]
public partial struct TestTransformNet
{
    public bool Active;
    public byte Team;
    [NetQuantize(0f, 200f, 12)]
    public float Health;
    public Vector3 Pos;
    public Quaternion Rot;
}
