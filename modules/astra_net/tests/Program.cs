using System;
using System.Collections.Generic;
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

// 8b. ENetAstraTransport MaxPeers clamp (2..4095)
{
    Assert(ENetAstraTransport.MaxPeers == 4095, "ENetAstraTransport.MaxPeers == 4095");
    Assert(ENetAstraTransport.ClampMaxPeers(0) == 2, "ClampMaxPeers(0) == 2");
    Assert(ENetAstraTransport.ClampMaxPeers(256) == 256, "ClampMaxPeers(256) == 256");
    Assert(ENetAstraTransport.ClampMaxPeers(4095) == 4095, "ClampMaxPeers(4095) == 4095");
    Assert(ENetAstraTransport.ClampMaxPeers(9999) == 4095, "ClampMaxPeers(9999) == 4095");
}

Console.WriteLine("AstraNetTests Phase 2: ALL PASSED");

// 9. Native ABI coverage: parity vs managed fallbacks + native-only checks.
//    (Runs only inside a host process that exports astra_net_abi_*, i.e. the
//    editor. Outside the editor the managed sections above still run.)
if (AstraNetNativeAbi.IsAvailable)
{
    unsafe
    {
        // 9a. astra_net_check_version: native-only (managed has no fallback by design).
        Assert(System.Runtime.InteropServices.NativeLibrary.TryGetExport(
            System.Runtime.InteropServices.NativeLibrary.GetMainProgramHandle(), "astra_net_check_version", out nint pCv),
            "astra_net_check_version export missing");
        delegate* unmanaged[Cdecl]<byte*, byte*, int> checkVersion = (delegate* unmanaged[Cdecl]<byte*, byte*, int>)pCv;
        byte[] cvA = System.Text.Encoding.ASCII.GetBytes("1.0.0\0");
        byte[] cvB = System.Text.Encoding.ASCII.GetBytes("1.0.0\0");
        byte[] cvC = System.Text.Encoding.ASCII.GetBytes("1.0.1\0");
        byte[] cvEmpty = new byte[] { 0 };
        fixed (byte* pa = cvA) fixed (byte* pb = cvB) fixed (byte* pc = cvC) fixed (byte* pe = cvEmpty)
        {
            Assert(checkVersion(pa, pb) == 1, "check_version(equal) must be 1");
            Assert(checkVersion(pa, pc) == 0, "check_version(differ) must be 0");
            Assert(checkVersion(pa, pe) == 0, "check_version(empty) must be 0");
            Assert(checkVersion((byte*)nint.Zero, pb) == 0, "check_version(null) must be 0");
        }

        // 9b. Delta codec: native vs managed bit-exact across edge cases.
        (byte[] Baseline, byte[] Current)[] deltaCases = new (byte[], byte[])[5];

        byte[] base1 = new byte[4096];
        byte[] cur1 = new byte[4096];
        for (int i = 0; i < 4096; i++)
        {
            base1[i] = (byte)((i * 31) & 0xFF);
            cur1[i] = base1[i];
        }
        for (int i = 64; i < 264; i++) cur1[i] ^= 0x5A; // sparse mutations
        deltaCases[0] = (base1, cur1);

        byte[] base2 = Array.Empty<byte>();
        deltaCases[1] = (base2, Array.Empty<byte>()); // empty

        byte[] base3 = new byte[1024];
        byte[] cur3 = new byte[1024];
        for (int i = 0; i < 1024; i++) base3[i] = (byte)(i & 0xFF);
        Array.Copy(base3, 0, cur3, 0, 1024);
        for (int i = 100; i < 400; i++) cur3[i] = 0; // 300-byte zero-XOR run (RLE cap 128)
        deltaCases[2] = (base3, cur3);

        byte[] base4 = new byte[1024];
        byte[] cur4 = new byte[1024];
        for (int i = 0; i < 1024; i++) base4[i] = (byte)(i & 0xFF);
        Array.Copy(base4, 0, cur4, 0, 1024);
        for (int i = 100; i < 300; i++) cur4[i] ^= 0xFF; // 200-byte literal run
        deltaCases[3] = (base4, cur4);

        byte[] base5 = new byte[512];
        byte[] cur5 = new byte[512];
        for (int i = 0; i < 512; i++)
        {
            base5[i] = (byte)((i * 7) & 0xFF);
            cur5[i] = (byte)((i * 7 + (i % 3)) & 0xFF); // mostly-zero XOR, some literals
        }
        deltaCases[4] = (base5, cur5);

        for (int c = 0; c < deltaCases.Length; c++)
        {
            var (bArr, cArr) = deltaCases[c];
            byte[] outN = new byte[2048];
            byte[] outM = new byte[2048];
            int ln = NetDeltaCodec.Encode(bArr, cArr, outN);
            int lm = NetDeltaCodec.EncodeManaged(bArr, cArr, outM);
            Assert(ln == lm, $"delta encode case {c}: native {ln} != managed {lm}");
            Assert(ln >= 0, $"delta encode case {c} failed");
            Assert(outN.AsSpan(0, ln).SequenceEqual(outM.AsSpan(0, lm)), $"delta encode case {c}: bytes differ");

            byte[] decN = new byte[Math.Max(4096, cArr.Length)];
            byte[] decM = new byte[Math.Max(4096, cArr.Length)];
            int dn = NetDeltaCodec.Decode(bArr, outN.AsSpan(0, ln), decN);
            int dm = NetDeltaCodec.DecodeManaged(bArr, outN.AsSpan(0, ln), decM);
            Assert(dn == cArr.Length && dm == cArr.Length, $"delta decode case {c}: {dn}/{dm} vs {cArr.Length}");
            Assert(decN.AsSpan(0, dn).SequenceEqual(cArr), $"delta decode case {c}: native mismatch");
            Assert(decN.AsSpan(0, dn).SequenceEqual(decM.AsSpan(0, dm)), $"delta decode case {c}: native/managed differ");

            // Undersized output must fail identically.
            byte[] tiny = new byte[Math.Max(1, ln / 2)];
            Assert(NetDeltaCodec.Encode(bArr, cArr, tiny) == -1 || NetDeltaCodec.Encode(bArr, cArr, tiny) == lm,
                "delta encode overflow behavior must be deterministic");
        }

        // 9c. Quaternion quantization: native vs managed bit-exact + round-trip.
        uint lcg = 0x12345678u;
        for (int i = 0; i < 64; i++)
        {
            lcg = lcg * 1664525u + 1013904223u; float qx = (float)(lcg / 4294967295.0) * 3.0f - 1.5f;
            lcg = lcg * 1664525u + 1013904223u; float qy = (float)(lcg / 4294967295.0) * 3.0f - 1.5f;
            lcg = lcg * 1664525u + 1013904223u; float qz = (float)(lcg / 4294967295.0) * 3.0f - 1.5f;
            lcg = lcg * 1664525u + 1013904223u; float qw = (float)(lcg / 4294967295.0) * 3.0f - 1.5f;
            var q = new Quaternion(qx, qy, qz, qw);

            uint packedN = AstraNetNativeAbi.QuantizeQuatFn(q.X, q.Y, q.Z, q.W);
            uint packedM = NetBitWriter.PackQuatManaged(q);
            Assert(packedN == packedM, $"quat case {i}: native pack {packedN:X8} != managed {packedM:X8}");

            float nx = 0, ny = 0, nz = 0, nw = 0;
            AstraNetNativeAbi.DequantizeQuatFn(packedN, &nx, &ny, &nz, &nw);
            Quaternion mq = NetBitReader.UnpackQuatManaged(packedN);
            Assert(MathF.Abs(nx - mq.X) < 1e-6f && MathF.Abs(ny - mq.Y) < 1e-6f &&
                   MathF.Abs(nz - mq.Z) < 1e-6f && MathF.Abs(nw - mq.W) < 1e-6f,
                   $"quat case {i}: dequant native/managed differ");
            var rn = new Quaternion(nx, ny, nz, nw);
            Assert(MathF.Abs(rn.Normalized().Dot(q.Normalized())) > 0.999f, $"quat case {i}: round-trip fidelity");
        }

        // 9d. NetSimulator: native vs managed must produce identical sequences.
        using var simN = new NetSimulator(0xDEADBEEFu, useNative: true);
        using var simM = new NetSimulator(0xDEADBEEFu, useNative: false);
        var profile = new NetSimProfile(50f, 5f, 10f);
        simN.Configure(profile);
        simM.Configure(profile);

        int enqN = 0, enqM = 0;
        Span<byte> pkt = stackalloc byte[8];
        for (int i = 0; i < 200; i++)
        {
            for (int k = 0; k < 8; k++) pkt[k] = (byte)(i * 3 + k);
            bool rn2 = simN.Enqueue(i * 10.0, 1, pkt);
            bool rm2 = simM.Enqueue(i * 10.0, 1, pkt);
            Assert(rn2 == rm2, $"sim enqueue {i}: native {rn2} != managed {rm2}");
            if (rn2) enqN++;
            if (rm2) enqM++;
        }
        Assert(enqN == enqM && enqN > 150 && enqN < 200, $"sim loss bounds: {enqN}/{enqM}");

        var seqN = new List<(byte Channel, byte[] Data)>();
        var seqM = new List<(byte Channel, byte[] Data)>();
        Span<byte> bufN = stackalloc byte[64];
        Span<byte> bufM = stackalloc byte[64];
        for (double now = 0.0; now <= 4000.0; now += 1.0)
        {
            int ln2 = simN.Poll(now, out byte chN, bufN);
            int lm2 = simM.Poll(now, out byte chM, bufM);
            Assert(ln2 == lm2, $"sim poll@{now}: native {ln2} != managed {lm2}");
            if (ln2 <= 0) continue;
            Assert(chN == chM, $"sim poll@{now}: channel differs");
            seqN.Add((chN, bufN.Slice(0, ln2).ToArray()));
            seqM.Add((chM, bufM.Slice(0, lm2).ToArray()));
        }
        Assert(seqN.Count == seqM.Count, $"sim delivered counts differ: {seqN.Count} vs {seqM.Count}");
        for (int i = 0; i < seqN.Count; i++)
            Assert(seqN[i].Channel == seqM[i].Channel && seqN[i].Data.SequenceEqual(seqM[i].Data),
                $"sim delivered packet {i} differs");
        Assert(seqN.Count == enqN, $"sim delivered {seqN.Count} != enqueued {enqN}");
    }

    Console.WriteLine("AstraNetNative: parity OK (check_version, Delta x5 cases, Quat x64, Sim x200 packets)");
}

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
