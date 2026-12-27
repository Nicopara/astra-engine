using System;
using System.Numerics;
using Astra.World;

static void Assert(bool cond, string msg)
{
    if (!cond) throw new InvalidOperationException("ASSERT FAILED: " + msg);
}

// 1. Discrete 128m Floating-Origin Rebase
var origin = new AstraWorldSectorCoord { Sx = 0, Sy = 0, Sz = 0 };
var noRebase = AstraWorldSystem.CheckRebase(origin, new Vector3(100, 0, -50), 128.0, 2);
Assert(noRebase.Rebased == 0, "Should not rebase within 2 sectors (256m)");

var rebase = AstraWorldSystem.CheckRebase(origin, new Vector3(300, 0, -260), 128.0, 2);
Assert(rebase.Rebased == 1 && rebase.NewOrigin.Sx == 2 && rebase.NewOrigin.Sz == -3, $"Expected origin (2,0,-3), got ({rebase.NewOrigin.Sx},{rebase.NewOrigin.Sy},{rebase.NewOrigin.Sz})");
Assert(MathF.Abs(rebase.ShiftX + 256f) < 0.01f, $"Expected -256m shift, got {rebase.ShiftX}");

// 2. Deterministic PCG Scatter & Anti-Xray Underground Points
Span<AstraWorldPcgPoint> pts1 = stackalloc AstraWorldPcgPoint[16];
Span<AstraWorldPcgPoint> pts2 = stackalloc AstraWorldPcgPoint[16];
int n1 = AstraWorldSystem.ScatterSector(3, -5, 128.0, 4, 0.8f, 42, pts1);
int n2 = AstraWorldSystem.ScatterSector(3, -5, 128.0, 4, 0.8f, 42, pts2);
Assert(n1 == 16 && n2 == 16 && Math.Abs(pts1[7].AbsX - pts2[7].AbsX) < 1e-6, "PCG scatter must be deterministic");

Span<AstraWorldPcgPoint> ug = stackalloc AstraWorldPcgPoint[8];
int nug = AstraWorldSystem.GenerateUndergroundPoints(1, 2, 128.0, 4f, 30f, 8, 99, ug);
Assert(nug == 8 && ug[0].AbsY <= -4f && ug[0].AbsY >= -30f, $"Underground depth out of range: {ug[0].AbsY}");

// 3. Minecraft-style Seed Parser + NMS Hierarchy & Portal Code + PlanetDNA
ulong numSeed = AstraWorldSystem.ParseSeed("133742");
Assert(numSeed == 133742UL, $"Numeric seed mismatch: {numSeed}");
ulong negSeed = AstraWorldSystem.ParseSeed("-42");
Assert(negSeed == unchecked((ulong)(-42L)), $"Negative seed mismatch: {negSeed}");
ulong txtA = AstraWorldSystem.ParseSeed("astra-world");
ulong txtB = AstraWorldSystem.ParseSeed("astra-world");
ulong txtC = AstraWorldSystem.ParseSeed("no-mans-sky");
Assert(txtA == txtB && txtA != txtC, "Text seed hashing must be deterministic and distinct");

var addr = new AstraWorldPlanetAddress { UniverseSeed = txtA, GalaxyId = 3, SysX = -12, SysY = 4, SysZ = 99, PlanetIndex = 2 };
string portal = AstraWorldSystem.FormatPortalCode(addr);
Assert(AstraWorldSystem.TryParsePortalCode(portal, txtA, out var parsed) &&
       parsed.GalaxyId == 3 && parsed.SysX == -12 && parsed.SysY == 4 && parsed.SysZ == 99 && parsed.PlanetIndex == 2,
       $"Portal code roundtrip failed: {portal}");

var dna1 = AstraWorldSystem.GeneratePlanetDna(addr);
var dna2 = AstraWorldSystem.GeneratePlanetDna(addr);
var addrOther = addr; addrOther.PlanetIndex = 3;
var dna3 = AstraWorldSystem.GeneratePlanetDna(addrOther);
Assert(dna1.PlanetSeed == dna2.PlanetSeed && dna1.TerrainSeed == dna2.TerrainSeed, "PlanetDNA must be deterministic");
Assert(dna1.PlanetSeed != dna3.PlanetSeed, "Adjacent planet index must produce distinct PlanetDNA");

// ============================================================================
// Native vs managed parity + deterministic native-only golden.
// Where a managed implementation exists it must match the native ABI exactly;
// PlanetDNA additionally gets an in-test port of astra_world_abi.cpp as a
// native-only golden.
// ============================================================================
if (AstraWorldAbi.IsAvailable)
{
    // CheckRebase: native vs managed parity + spec golden.
    (AstraWorldSectorCoord Origin, Vector3 Anchor, int Threshold)[] rebaseCases =
    {
        (new AstraWorldSectorCoord { Sx = 0, Sy = 0, Sz = 0 }, new Vector3(100, 0, -50), 2),
        (new AstraWorldSectorCoord { Sx = 0, Sy = 0, Sz = 0 }, new Vector3(300, 0, -260), 2),
        (new AstraWorldSectorCoord { Sx = 5, Sy = -1, Sz = 0 }, new Vector3(-700, 400, 61), 3),
        (new AstraWorldSectorCoord { Sx = -2, Sy = 0, Sz = 7 }, new Vector3(0.5f, -0.5f, 0.5f), 1),
    };
    foreach (var (o, anchor, threshold) in rebaseCases)
    {
        var rn = AstraWorldSystem.CheckRebase(o, anchor, 128.0, threshold);
        var rm = AstraWorldSystem.CheckRebaseManaged(o, anchor.X, anchor.Y, anchor.Z, 128.0, threshold);
        Assert(rn.Rebased == rm.Rebased && SameCoord(rn.NewOrigin, rm.NewOrigin) &&
               rn.ShiftX == rm.ShiftX && rn.ShiftY == rm.ShiftY && rn.ShiftZ == rm.ShiftZ,
               $"CheckRebase native/managed mismatch for anchor {anchor}");
    }
    // Spec golden for the 300/-260 case (must hold in native mode too).
    var golden = AstraWorldSystem.CheckRebase(new AstraWorldSectorCoord(), new Vector3(300, 0, -260), 128.0, 2);
    Assert(golden.Rebased == 1 && golden.NewOrigin.Sx == 2 && golden.NewOrigin.Sy == 0 && golden.NewOrigin.Sz == -3,
        "CheckRebase native golden origin mismatch");
    // dx = floor(300/128) = 2, dz = floor(-260/128) = -3 -> shifts -2*dx*sec, -2*dz*sec.
    Assert(MathF.Abs(golden.ShiftX + 256f) < 0.01f && MathF.Abs(golden.ShiftZ - 384f) < 0.01f,
        "CheckRebase native golden shift mismatch");

    // AbsToLocal: native vs managed parity.
    (AstraWorldSectorCoord Origin, double X, double Y, double Z)[] absCases =
    {
        (new AstraWorldSectorCoord { Sx = 0, Sy = 0, Sz = 0 }, 10.0, 20.0, 30.0),
        (new AstraWorldSectorCoord { Sx = 3, Sy = -1, Sz = 2 }, 512.75, -128.25, 384.5),
        (new AstraWorldSectorCoord { Sx = -10, Sy = 0, Sz = 10 }, -1280.0, 0.0, 1280.0),
    };
    foreach (var (o, x, y, z) in absCases)
    {
        Vector3 ln = AstraWorldSystem.AbsToLocal(o, 128.0, x, y, z);
        Vector3 lm = AstraWorldSystem.AbsToLocalManaged(o, 128.0, x, y, z);
        Assert(ln == lm, $"AbsToLocal native/managed mismatch for ({x},{y},{z}): {ln} vs {lm}");
    }

    // ScatterSector + GenerateUndergroundPoints: native vs managed bit-exact.
    (long, long, double, int, float, uint)[] scatterCases =
    {
        (3, -5, 128.0, 4, 0.8f, 42),
        (0, 0, 64.0, 8, 0.0f, 7),
        (-17, 999, 256.0, 16, 0.95f, 0xA5A5U),
    };
    AstraWorldPcgPoint[] pn = new AstraWorldPcgPoint[64];
    AstraWorldPcgPoint[] pm = new AstraWorldPcgPoint[64];
    foreach (var (sx, sz, sec, dim, jit, seed) in scatterCases)
    {
        int nn = AstraWorldSystem.ScatterSector(sx, sz, sec, dim, jit, seed, pn);
        int nm = AstraWorldSystem.ScatterSectorManaged(sx, sz, sec, dim, jit, seed, pm);
        Assert(nn == nm, $"ScatterSector native/managed count mismatch ({nn} vs {nm})");
        for (int i = 0; i < nn; i++)
            Assert(SamePcgPoint(pn[i], pm[i]), $"ScatterSector native/managed point mismatch at {i}");
    }
    (long, long, double, float, float, int, uint)[] ugCases =
    {
        (1, 2, 128.0, 4f, 30f, 8, 99),
        (-3, 7, 64.0, 0f, 10f, 4, 5),
        (12345, -12345, 4096.0, 10f, 200f, 16, 0xCAFEBABEU),
    };
    foreach (var (sx, sz, sec, dmin, dmax, count, seed) in ugCases)
    {
        int nn = AstraWorldSystem.GenerateUndergroundPoints(sx, sz, sec, dmin, dmax, count, seed, pn);
        int nm = AstraWorldSystem.GenerateUndergroundPointsManaged(sx, sz, sec, dmin, dmax, count, seed, pm);
        Assert(nn == nm, $"GenerateUndergroundPoints native/managed count mismatch");
        for (int i = 0; i < nn; i++)
            Assert(SamePcgPoint(pn[i], pm[i]), $"GenerateUndergroundPoints native/managed point mismatch at {i}");
    }

    // ParseSeed: native vs managed parity.
    string[] seedInputs = { "133742", "-42", "astra-world", "", "   7  ", "9223372036854775807", "18446744073709551615", "no-mans-sky 42" };
    foreach (string s in seedInputs)
    {
        ulong sn = AstraWorldSystem.ParseSeed(s);
        ulong sm = AstraWorldSystem.ParseSeedManaged(s);
        Assert(sn == sm, $"ParseSeed native/managed mismatch for \"{s}\": {sn:X16} vs {sm:X16}");
    }

    // DeriveSeed + HashPlanetAddress: native vs managed parity.
    (ulong, ulong, ulong, ulong)[] deriveCases =
    {
        (12345UL, 1UL, 2UL, 3UL),
        (0xDEADBEEFCAFEF00DUL, 0, 0, 0),
        (0x9e3779b97f4a7c15UL, 1 << 40, 2 << 32, 3 << 24),
    };
    foreach (var (parent, a, b, c) in deriveCases)
    {
        ulong dn = AstraWorldSystem.DeriveSeed(parent, a, b, c);
        ulong dm = AstraWorldSystem.DeriveSeedManaged(parent, a, b, c);
        Assert(dn == dm, $"DeriveSeed native/managed mismatch");
    }

    AstraWorldPlanetAddress[] addrs =
    {
        new AstraWorldPlanetAddress { UniverseSeed = txtA, GalaxyId = 3, SysX = -12, SysY = 4, SysZ = 99, PlanetIndex = 2 },
        new AstraWorldPlanetAddress { UniverseSeed = 0, GalaxyId = 0, SysX = 0, SysY = 0, SysZ = 0, PlanetIndex = 0 },
        new AstraWorldPlanetAddress { UniverseSeed = 0xFFFFFFFFFFFFFFFFUL, GalaxyId = 0xFFFFFFFFU, SysX = -2147483648, SysY = 2147483647, SysZ = -1, PlanetIndex = 0xDEADBEEFU },
    };
    foreach (var a in addrs)
    {
        ulong hn = AstraWorldSystem.HashPlanetAddress(a);
        ulong hm = AstraWorldSystem.HashPlanetAddressManaged(a);
        Assert(hn == hm, $"HashPlanetAddress native/managed mismatch");
        // Native-only golden: in-test port of planet_address_hash / derive_seed.
        ulong refS = SplitMix64Ref(a.UniverseSeed ^ ((ulong)a.GalaxyId * 0x517cc1b727220a95UL));
        refS = DeriveSeedRef(refS, (uint)(int)a.SysX, (uint)(int)a.SysY, (uint)(int)a.SysZ);
        ulong refHash = SplitMix64Ref(refS ^ ((ulong)a.PlanetIndex * 0xd6e8feb86659fd93UL));
        Assert(hn == refHash, $"HashPlanetAddress native golden mismatch: {hn:X16} vs {refHash:X16}");
    }

    // FormatPortalCode + TryParsePortalCode: native vs managed parity.
    foreach (var a in addrs)
    {
        string cn = AstraWorldSystem.FormatPortalCode(a);
        string cm = AstraWorldSystem.FormatPortalCodeManaged(a);
        Assert(cn == cm, $"FormatPortalCode native/managed mismatch: {cn} vs {cm}");
        Assert(AstraWorldSystem.TryParsePortalCode(cn, a.UniverseSeed, out var pnAddr) &&
               pnAddr.GalaxyId == (a.GalaxyId & 0xFFFFU) &&
               pnAddr.SysX == Math.Clamp(a.SysX, -32768, 32767) &&
               pnAddr.SysY == Math.Clamp(a.SysY, -32768, 32767) &&
               pnAddr.SysZ == Math.Clamp(a.SysZ, -32768, 32767) &&
               pnAddr.PlanetIndex == (a.PlanetIndex & 0xFFU),
               $"TryParsePortalCode native roundtrip failed for {cn}");
        Assert(AstraWorldSystem.TryParsePortalCodeManaged(cn, a.UniverseSeed, out var pmAddr) && SameAddress(pnAddr, pmAddr),
               $"TryParsePortalCode native/managed mismatch for {cn}");
    }
    Assert(!AstraWorldSystem.TryParsePortalCode("not-a-code", txtA, out _), "Invalid portal code must be rejected (native)");
    Assert(!AstraWorldSystem.TryParsePortalCode("000300D400040063012", txtA, out _), "19-hex portal code must be rejected (native)");

    // GeneratePlanetDna: native-only golden (in-test port of astra_world_abi.cpp).
    for (int trial = 0; trial < 32; trial++)
    {
        var taddr = new AstraWorldPlanetAddress
        {
            UniverseSeed = SplitMix64Ref(0xF00D000000000000UL ^ (ulong)trial),
            GalaxyId = (uint)trial,
            SysX = (trial % 7 == 0) ? -1000 : trial * 17,
            SysY = (trial % 11 == 0) ? 2147483647 : -trial * 3,
            SysZ = trial * 5,
            PlanetIndex = (uint)(trial * 31),
        };
        var dna = AstraWorldSystem.GeneratePlanetDna(taddr);
        var refDna = ReferencePlanetDna(taddr);
        Assert(dna.PlanetSeed == refDna.PlanetSeed && dna.TerrainSeed == refDna.TerrainSeed &&
               dna.BiomeSeed == refDna.BiomeSeed && dna.CaveSeed == refDna.CaveSeed &&
               dna.ScatterSeed == refDna.ScatterSeed && dna.PoiSeed == refDna.PoiSeed,
               $"GeneratePlanetDna native golden seed mismatch (trial {trial})");
        Assert(dna.Archetype == refDna.Archetype, $"GeneratePlanetDna native golden archetype mismatch (trial {trial})");
        Assert(Math.Abs(dna.RadiusM - refDna.RadiusM) < 0.01, $"GeneratePlanetDna native golden radius mismatch (trial {trial})");
        float[] nf = { dna.TerrainAmplitudeM, dna.MacroFrequency, dna.CaveStrength, dna.OverhangStrength, dna.SeaLevelOffsetM, dna.GravityMps2, dna.AtmosphereDensity, dna.HazardIntensity };
        float[] rf = { refDna.TerrainAmplitudeM, refDna.MacroFrequency, refDna.CaveStrength, refDna.OverhangStrength, refDna.SeaLevelOffsetM, refDna.GravityMps2, refDna.AtmosphereDensity, refDna.HazardIntensity };
        for (int f = 0; f < nf.Length; f++)
            Assert(Math.Abs(nf[f] - rf[f]) < 1e-6f, $"GeneratePlanetDna native golden field {f} mismatch (trial {trial}): {nf[f]} vs {rf[f]}");
        (float, float, float)[] nrgb = { (dna.SkyR, dna.SkyG, dna.SkyB), (dna.FogR, dna.FogG, dna.FogB), (dna.WaterR, dna.WaterG, dna.WaterB), (dna.PrimaryR, dna.PrimaryG, dna.PrimaryB), (dna.SecondaryR, dna.SecondaryG, dna.SecondaryB), (dna.DeepR, dna.DeepG, dna.DeepB) };
        (float, float, float)[] rrgb = { (refDna.SkyR, refDna.SkyG, refDna.SkyB), (refDna.FogR, refDna.FogG, refDna.FogB), (refDna.WaterR, refDna.WaterG, refDna.WaterB), (refDna.PrimaryR, refDna.PrimaryG, refDna.PrimaryB), (refDna.SecondaryR, refDna.SecondaryG, refDna.SecondaryB), (refDna.DeepR, refDna.DeepG, refDna.DeepB) };
        for (int f = 0; f < 6; f++)
            Assert(nrgb[f] == rrgb[f], $"GeneratePlanetDna native golden color {f} mismatch (trial {trial})");
    }

    Console.WriteLine("AstraWorldNative: parity OK (CheckRebase, AbsToLocal, Scatter, Underground, Seed, Derive, AddressHash, PortalCode) + PlanetDNA golden x32");

    // GeneratePlanetDnaEx native vs managed parity across 15m, 100m, 6371km
    if (AstraWorldAbi.HasPlanetGenProfile)
    {
        var exAddr = new AstraWorldPlanetAddress { UniverseSeed = 0xCAFEBABE12345678UL, GalaxyId = 3, SysX = 12, SysY = -4, SysZ = 99, PlanetIndex = 2 };
        var profiles = new[]
        {
            new AstraWorldPlanetGenProfile { MinRadiusM = 15.0, MaxRadiusM = 15.0, AmplitudeRatio = 0.1f, GravityOverrideMps2 = 8.5f, ArchetypeOverride = 2, ScaleBand = (int)AstraWorldScaleBand.MicroPlanetoid },
            new AstraWorldPlanetGenProfile { MinRadiusM = 100.0, MaxRadiusM = 100.0, AmplitudeRatio = 0.0f, GravityOverrideMps2 = 0.0f, ArchetypeOverride = -1, ScaleBand = (int)AstraWorldScaleBand.MicroPlanetoid },
            new AstraWorldPlanetGenProfile { MinRadiusM = 6_371_000.0, MaxRadiusM = 6_371_000.0, AmplitudeRatio = 0.0f, GravityOverrideMps2 = 9.81f, ArchetypeOverride = 0, ScaleBand = (int)AstraWorldScaleBand.Planet },
        };
        for (int i = 0; i < profiles.Length; i++)
        {
            var nat = AstraWorldSystem.GeneratePlanetDnaEx(exAddr, profiles[i]);
            var man = AstraWorldSystem.GeneratePlanetDnaExManaged(exAddr, profiles[i]);
            Assert(Math.Abs(nat.RadiusM - man.RadiusM) < 1e-6, $"GeneratePlanetDnaEx radius parity mismatch at {i}: {nat.RadiusM} vs {man.RadiusM}");
            Assert(nat.Archetype == man.Archetype, $"GeneratePlanetDnaEx archetype parity mismatch at {i}");
            Assert(Math.Abs(nat.TerrainAmplitudeM - man.TerrainAmplitudeM) < 1e-4f, $"GeneratePlanetDnaEx amp parity mismatch at {i}");
            Assert(Math.Abs(nat.MacroFrequency - man.MacroFrequency) < 1e-6f, $"GeneratePlanetDnaEx freq parity mismatch at {i}");
            Assert(Math.Abs(nat.GravityMps2 - man.GravityMps2) < 1e-5f, $"GeneratePlanetDnaEx gravity parity mismatch at {i}");
        }
        Console.WriteLine("AstraWorldNative: GeneratePlanetDnaEx parity OK (15m, 100m, 6371km)");
    }
}

// Managed GeneratePlanetDnaEx scale tests (15m, 100m, 6371km)
{
    var exAddr = new AstraWorldPlanetAddress { UniverseSeed = 0xCAFEBABE12345678UL, GalaxyId = 3, SysX = 12, SysY = -4, SysZ = 99, PlanetIndex = 2 };
    var p15 = AstraWorldSystem.GeneratePlanetDnaExManaged(exAddr, new AstraWorldPlanetGenProfile
    {
        MinRadiusM = 15.0,
        MaxRadiusM = 15.0,
        AmplitudeRatio = 0.1f,
        GravityOverrideMps2 = 7.5f,
        ArchetypeOverride = 5,
        ScaleBand = (int)AstraWorldScaleBand.MicroPlanetoid,
    });
    Assert(Math.Abs(p15.RadiusM - 15.0) < 1e-6, $"Expected 15m radius, got {p15.RadiusM}");
    Assert(Math.Abs(p15.TerrainAmplitudeM - 1.5f) < 1e-4f, $"Expected 1.5m amplitude, got {p15.TerrainAmplitudeM}");
    Assert(Math.Abs(p15.GravityMps2 - 7.5f) < 1e-4f, $"Expected 7.5 gravity, got {p15.GravityMps2}");
    Assert(p15.Archetype == 5, $"Expected archetype 5, got {p15.Archetype}");
    Assert(p15.RadiusM * p15.MacroFrequency >= 2.0 && p15.RadiusM * p15.MacroFrequency <= 5.5,
        $"Expected coherent 15m noise_scale, got {p15.RadiusM * p15.MacroFrequency}");

    var p100 = AstraWorldSystem.GeneratePlanetDnaExManaged(exAddr, new AstraWorldPlanetGenProfile
    {
        MinRadiusM = 100.0,
        MaxRadiusM = 100.0,
        ArchetypeOverride = -1,
        ScaleBand = (int)AstraWorldScaleBand.MicroPlanetoid,
    });
    Assert(Math.Abs(p100.RadiusM - 100.0) < 1e-6, $"Expected 100m radius, got {p100.RadiusM}");
    Assert(p100.TerrainAmplitudeM >= 5.0f && p100.TerrainAmplitudeM <= 20.0f, $"Unexpected 100m amplitude {p100.TerrainAmplitudeM}");

    var pEarth = AstraWorldSystem.GeneratePlanetDnaExManaged(exAddr, new AstraWorldPlanetGenProfile
    {
        MinRadiusM = 6_371_000.0,
        MaxRadiusM = 6_371_000.0,
        ArchetypeOverride = -1,
        ScaleBand = (int)AstraWorldScaleBand.Planet,
    });
    Assert(Math.Abs(pEarth.RadiusM - 6_371_000.0) < 1e-3, $"Expected 6371km radius, got {pEarth.RadiusM}");
    Assert(pEarth.TerrainAmplitudeM > 1000f, $"Expected macro amplitude > 1km, got {pEarth.TerrainAmplitudeM}");
}

// ============================================================================
// Phase 2: Milky Way-scale Galaxy Density Field & Lazy Star-Cell Catalog
// ============================================================================
{
    var mw = AstraWorldGalaxyProfile.MilkyWayDefault(AstraWorldSystem.ParseSeed("milky-way-phase2"), 0);

    // 1. Bulge > mid-disk > rim > void == 0
    float dBulge = AstraWorldSystem.SampleGalaxyDensity(mw, 0.0, 0.0, 0.0);
    float dMid = AstraWorldSystem.SampleGalaxyDensity(mw, 25000.0, 0.0, 0.0);
    float dRim = AstraWorldSystem.SampleGalaxyDensity(mw, 50000.0, 0.0, 0.0);
    float dVoid = AstraWorldSystem.SampleGalaxyDensity(mw, 65000.0, 0.0, 0.0);
    float dHighVoid = AstraWorldSystem.SampleGalaxyDensity(mw, 0.0, 20000.0, 0.0);
    Assert(dBulge > 0.85f && dBulge <= 1.0f, $"Bulge density unexpected: {dBulge}");
    Assert(dBulge > dMid && dMid > dRim && dRim > 0.0f, $"Expected bulge > mid > rim > 0, got {dBulge}, {dMid}, {dRim}");
    Assert(dVoid == 0.0f && dHighVoid == 0.0f, $"Void density must be 0, got radial={dVoid}, vertical={dHighVoid}");

    // 2. Spiral arms > inter-arm gaps at r = 25,000 ly
    float minArm = float.MaxValue, maxArm = 0.0f;
    for (int i = 0; i < 64; i++)
    {
        double theta = (Math.PI * 2.0 * i) / 64.0;
        float d = AstraWorldSystem.SampleGalaxyDensity(mw, 25000.0 * Math.Cos(theta), 0.0, 25000.0 * Math.Sin(theta));
        minArm = Math.Min(minArm, d);
        maxArm = Math.Max(maxArm, d);
    }
    Assert(maxArm > minArm * 1.5f, $"Expected spiral arms > inter-arm gaps, got max={maxArm}, min={minArm}");

    // 3. All 5 morphologies valid & bounded, Ring has peak > inner gap
    foreach (AstraWorldGalaxyMorphology morph in Enum.GetValues<AstraWorldGalaxyMorphology>())
    {
        var prof = mw;
        prof.Morphology = (int)morph;
        float dc = AstraWorldSystem.SampleGalaxyDensity(prof, 0.0, 0.0, 0.0);
        float dv = AstraWorldSystem.SampleGalaxyDensity(prof, 65000.0, 0.0, 0.0);
        Assert(dc > 0.0f && dc <= 1.0f, $"Morphology {morph} center density out of range: {dc}");
        Assert(dv == 0.0f, $"Morphology {morph} void density must be 0: {dv}");
    }
    var ringProf = mw;
    ringProf.Morphology = (int)AstraWorldGalaxyMorphology.Ring;
    float ringGap = AstraWorldSystem.SampleGalaxyDensity(ringProf, 16000.0, 0.0, 0.0);
    float ringPeak = AstraWorldSystem.SampleGalaxyDensity(ringProf, 52850.0 * 0.62, 0.0, 0.0);
    Assert(ringPeak > ringGap * 2.0f, $"Ring peak ({ringPeak}) should exceed inner gap ({ringGap})");

    // 4. Deterministic cell star estimation & generation
    int voidCount = AstraWorldSystem.EstimateCellStarCount(mw, 5000, 0, 5000);
    Assert(voidCount == 0, $"Void cell must have 0 stars, got {voidCount}");

    int coreCount = AstraWorldSystem.EstimateCellStarCount(mw, 0, 0, 0);
    Assert(coreCount > 0 && coreCount <= 128, $"Core cell count out of range: {coreCount}");

    AstraWorldStarSummary[] starsA = new AstraWorldStarSummary[128];
    AstraWorldStarSummary[] starsB = new AstraWorldStarSummary[128];
    int nA = AstraWorldSystem.GenerateCellStars(mw, 12, -1, 34, starsA);
    int nB = AstraWorldSystem.GenerateCellStars(mw, 12, -1, 34, starsB);
    Assert(nA == nB && nA > 0, $"Cell star generation must be deterministic and non-empty in disk: {nA} vs {nB}");
    for (int i = 0; i < nA; i++)
    {
        Assert(SameStarSummary(starsA[i], starsB[i]), $"Star {i} determinism mismatch");
        Assert(starsA[i].X_Ly >= 12 * 16.0 && starsA[i].X_Ly <= 13 * 16.0, $"Star {i} X out of cell");
        Assert(starsA[i].Y_Ly >= -1 * 16.0 && starsA[i].Y_Ly <= 0.0, $"Star {i} Y out of cell");
        Assert(starsA[i].Z_Ly >= 34 * 16.0 && starsA[i].Z_Ly <= 35 * 16.0, $"Star {i} Z out of cell");
        Assert(starsA[i].StarClass >= 0 && starsA[i].StarClass <= 6, $"Invalid star class: {starsA[i].StarClass}");
        Assert(starsA[i].PlanetCount >= 1 && starsA[i].PlanetCount <= 12, $"Invalid planet count: {starsA[i].PlanetCount}");
        Assert(starsA[i].Address.SysX == 12 && starsA[i].Address.SysY == -1 && starsA[i].Address.SysZ == 34 && starsA[i].Address.PlanetIndex == (uint)i,
            $"Star {i} address mismatch");
    }

    // 5. Portal-code range safety at ±52,850 ly (cell_size = 16 ly -> ±3303 cells, well within int16)
    int rimCellPos = (int)Math.Floor(52850.0 / 16.0);
    int rimCellNeg = (int)Math.Floor(-52850.0 / 16.0);
    Assert(rimCellPos <= short.MaxValue && rimCellNeg >= short.MinValue, $"Rim cells out of int16 range: {rimCellNeg}..{rimCellPos}");
    var rimAddrPos = new AstraWorldPlanetAddress { UniverseSeed = mw.UniverseSeed, GalaxyId = mw.GalaxyId, SysX = rimCellPos, SysY = 0, SysZ = rimCellNeg, PlanetIndex = 0 };
    string rimPortal = AstraWorldSystem.FormatPortalCode(rimAddrPos);
    Assert(AstraWorldSystem.TryParsePortalCode(rimPortal, mw.UniverseSeed, out var rimParsed) &&
           rimParsed.SysX == rimCellPos && rimParsed.SysY == 0 && rimParsed.SysZ == rimCellNeg,
           $"Portal code roundtrip failed at galaxy rim (±52,850 ly): {rimPortal}");

    // 6. Batch grid sampler
    float[] grid = new float[16 * 16];
    int gw = AstraWorldSystem.SampleGalaxyDensityGrid(mw, -40000.0, -40000.0, 5000.0, 5000.0, 0.0, 16, 16, grid);
    Assert(gw == 256, $"Expected 256 grid samples, got {gw}");
    for (int iz = 0; iz < 16; iz++)
    {
        for (int ix = 0; ix < 16; ix++)
        {
            float single = AstraWorldSystem.SampleGalaxyDensity(mw, -40000.0 + ix * 5000.0, 0.0, -40000.0 + iz * 5000.0);
            Assert(MathF.Abs(grid[iz * 16 + ix] - single) < 1e-6f, $"Grid mismatch at ({ix},{iz})");
        }
    }

    // 7. Native C++ vs Managed C# parity when native library is loaded
    if (AstraWorldAbi.HasGalaxyCatalog)
    {
        foreach (AstraWorldGalaxyMorphology morph in Enum.GetValues<AstraWorldGalaxyMorphology>())
        {
            var prof = mw;
            prof.Morphology = (int)morph;
            for (int s = -2; s <= 2; s++)
            {
                double x = s * 14500.0;
                double y = s * 250.0;
                double z = -s * 9500.0;
                float dn = AstraWorldSystem.SampleGalaxyDensity(prof, x, y, z);
                float dm = AstraWorldSystem.SampleGalaxyDensityManaged(prof, x, y, z);
                Assert(MathF.Abs(dn - dm) < 1e-5f, $"Galaxy density parity mismatch ({morph}) at ({x},{y},{z}): {dn} vs {dm}");
            }
        }

        int[] cellCoords = { 0, 12, -150, 2000, -3100 };
        foreach (int cx in cellCoords)
        {
            int cn = AstraWorldSystem.EstimateCellStarCount(mw, cx, 0, -cx / 2);
            int cm = AstraWorldSystem.EstimateCellStarCountManaged(mw, cx, 0, -cx / 2);
            Assert(cn == cm, $"Cell star count parity mismatch at cx={cx}: {cn} vs {cm}");

            AstraWorldStarSummary[] sn = new AstraWorldStarSummary[128];
            AstraWorldStarSummary[] sm = new AstraWorldStarSummary[128];
            int gn = AstraWorldSystem.GenerateCellStars(mw, cx, 0, -cx / 2, sn);
            int gm = AstraWorldSystem.GenerateCellStarsManaged(mw, cx, 0, -cx / 2, sm);
            Assert(gn == gm, $"GenerateCellStars count parity mismatch at cx={cx}: {gn} vs {gm}");
            for (int i = 0; i < gn; i++)
                Assert(SameStarSummary(sn[i], sm[i], 1e-4f), $"GenerateCellStars parity mismatch at cx={cx}, star={i}");
        }
        Console.WriteLine("AstraWorldNative: Phase 2 Galaxy Catalog parity OK");
    }
}

Console.WriteLine("PASS: AstraWorldTests (Rebase, PCG Scatter, Underground Points, Seed Hierarchy, Portal Codes, PlanetDNA, GalaxyCatalog" +
    (AstraWorldAbi.IsAvailable ? ", Native Parity + Golden)" : ")"));

// ============================================================================
// Reference port of astra_world_abi.cpp (native golden, test-local only).
// ============================================================================
static ulong SplitMix64Ref(ulong x)
{
    x += 0x9e3779b97f4a7c15UL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
    return x ^ (x >> 31);
}

static bool SameCoord(AstraWorldSectorCoord a, AstraWorldSectorCoord b)
    => a.Sx == b.Sx && a.Sy == b.Sy && a.Sz == b.Sz;

static bool SamePcgPoint(AstraWorldPcgPoint a, AstraWorldPcgPoint b)
    => a.AbsX == b.AbsX && a.AbsY == b.AbsY && a.AbsZ == b.AbsZ
        && a.YawRad == b.YawRad && a.Scale == b.Scale && a.Variant == b.Variant && a.Seed == b.Seed;

static bool SameAddress(AstraWorldPlanetAddress a, AstraWorldPlanetAddress b)
    => a.UniverseSeed == b.UniverseSeed && a.GalaxyId == b.GalaxyId && a.SysX == b.SysX
        && a.SysY == b.SysY && a.SysZ == b.SysZ && a.PlanetIndex == b.PlanetIndex;

static bool SameStarSummary(AstraWorldStarSummary a, AstraWorldStarSummary b, float tol = 0.0f)
    => SameAddress(a.Address, b.Address)
        && Math.Abs(a.X_Ly - b.X_Ly) <= tol
        && Math.Abs(a.Y_Ly - b.Y_Ly) <= tol
        && Math.Abs(a.Z_Ly - b.Z_Ly) <= tol
        && MathF.Abs(a.Luminosity - b.Luminosity) <= tol
        && MathF.Abs(a.TemperatureK - b.TemperatureK) <= tol
        && MathF.Abs(a.R - b.R) <= tol
        && MathF.Abs(a.G - b.G) <= tol
        && MathF.Abs(a.B - b.B) <= tol
        && a.StarClass == b.StarClass
        && a.PlanetCount == b.PlanetCount
        && a.Flags == b.Flags;

static ulong DeriveSeedRef(ulong parentSeed, ulong saltA, ulong saltB, ulong saltC)
{
    ulong s = SplitMix64Ref(parentSeed ^ (saltA * 0x9e3779b97f4a7c15UL));
    s = SplitMix64Ref(s ^ (saltB * 0xbf58476d1ce4e5b9UL));
    return SplitMix64Ref(s ^ (saltC * 0x94d049bb133111ebUL));
}

static float RandRangeRef(ref ulong rng, float lo, float hi)
{
    rng = SplitMix64Ref(rng);
    float t = (float)((rng >> 40) & 0xFFFFFFUL) / (float)0x1000000UL;
    return lo + t * (hi - lo);
}

static AstraWorldPlanetDna ReferencePlanetDna(in AstraWorldPlanetAddress addr)
{
    AstraWorldPlanetDna dna = default;
    ulong pseed = SplitMix64Ref(addr.UniverseSeed ^ ((ulong)addr.GalaxyId * 0x517cc1b727220a95UL));
    pseed = DeriveSeedRef(pseed, (uint)(int)addr.SysX, (uint)(int)addr.SysY, (uint)(int)addr.SysZ);
    pseed = SplitMix64Ref(pseed ^ ((ulong)addr.PlanetIndex * 0xd6e8feb86659fd93UL));
    dna.PlanetSeed = pseed;
    dna.TerrainSeed = (uint)(DeriveSeedRef(pseed, 1, 0, 0) & 0xFFFFFFFFUL);
    dna.BiomeSeed = (uint)(DeriveSeedRef(pseed, 2, 0, 0) & 0xFFFFFFFFUL);
    dna.CaveSeed = (uint)(DeriveSeedRef(pseed, 3, 0, 0) & 0xFFFFFFFFUL);
    dna.ScatterSeed = (uint)(DeriveSeedRef(pseed, 4, 0, 0) & 0xFFFFFFFFUL);
    dna.PoiSeed = (uint)(DeriveSeedRef(pseed, 5, 0, 0) & 0xFFFFFFFFUL);

    ulong rng = SplitMix64Ref(pseed ^ 0xA1B2C3D4E5F60718UL);
    dna.Archetype = (int)((rng >> 16) % 8UL);
    dna.RadiusM = RandRangeRef(ref rng, 1600.0f, 5200.0f);
    if (dna.Archetype == 6) dna.RadiusM *= 0.65;
    dna.TerrainAmplitudeM = RandRangeRef(ref rng, 85.0f, 340.0f);
    dna.MacroFrequency = RandRangeRef(ref rng, 0.00035f, 0.0014f);
    dna.CaveStrength = RandRangeRef(ref rng, 0.25f, 0.85f);
    dna.OverhangStrength = RandRangeRef(ref rng, 0.15f, 0.75f);
    dna.SeaLevelOffsetM = dna.Archetype == 7 ? RandRangeRef(ref rng, 12.0f, 45.0f)
        : (dna.Archetype == 1 || dna.Archetype == 6) ? -250.0f
        : RandRangeRef(ref rng, -25.0f, 15.0f);
    dna.GravityMps2 = dna.Archetype == 6 ? RandRangeRef(ref rng, 2.5f, 5.5f) : RandRangeRef(ref rng, 7.5f, 13.5f);
    dna.AtmosphereDensity = dna.Archetype == 6 ? RandRangeRef(ref rng, 0.02f, 0.15f) : RandRangeRef(ref rng, 0.65f, 1.35f);
    dna.HazardIntensity = dna.Archetype == 0 || dna.Archetype == 5 ? RandRangeRef(ref rng, 0.0f, 0.25f) : RandRangeRef(ref rng, 0.35f, 1.0f);

    switch (dna.Archetype)
    {
        case 0: dna = SetRgb(dna, (0.28f, 0.62f, 0.96f), (0.55f, 0.78f, 0.95f), (0.08f, 0.42f, 0.72f), (0.24f, 0.64f, 0.30f), (0.46f, 0.34f, 0.22f), (0.28f, 0.30f, 0.34f)); break;
        case 1: dna = SetRgb(dna, (0.92f, 0.68f, 0.42f), (0.95f, 0.78f, 0.56f), (0.18f, 0.55f, 0.58f), (0.86f, 0.66f, 0.36f), (0.68f, 0.36f, 0.22f), (0.36f, 0.24f, 0.20f)); break;
        case 2: dna = SetRgb(dna, (0.52f, 0.80f, 0.98f), (0.78f, 0.90f, 0.99f), (0.15f, 0.55f, 0.78f), (0.88f, 0.94f, 0.99f), (0.46f, 0.68f, 0.86f), (0.22f, 0.32f, 0.46f)); break;
        case 3: dna = SetRgb(dna, (0.42f, 0.16f, 0.12f), (0.58f, 0.24f, 0.16f), (0.98f, 0.32f, 0.05f), (0.18f, 0.16f, 0.18f), (0.42f, 0.18f, 0.12f), (0.85f, 0.26f, 0.08f)); break;
        case 4: dna = SetRgb(dna, (0.48f, 0.74f, 0.24f), (0.60f, 0.82f, 0.32f), (0.42f, 0.85f, 0.18f), (0.45f, 0.68f, 0.24f), (0.34f, 0.40f, 0.28f), (0.22f, 0.28f, 0.20f)); break;
        case 5: dna = SetRgb(dna, (0.34f, 0.78f, 0.86f), (0.66f, 0.52f, 0.88f), (0.12f, 0.72f, 0.68f), (0.22f, 0.76f, 0.62f), (0.58f, 0.32f, 0.74f), (0.24f, 0.26f, 0.38f)); break;
        case 6: dna = SetRgb(dna, (0.04f, 0.05f, 0.08f), (0.12f, 0.13f, 0.16f), (0.20f, 0.22f, 0.26f), (0.54f, 0.54f, 0.56f), (0.36f, 0.36f, 0.40f), (0.22f, 0.22f, 0.25f)); break;
        default: dna = SetRgb(dna, (0.18f, 0.66f, 0.98f), (0.46f, 0.82f, 0.96f), (0.04f, 0.54f, 0.82f), (0.84f, 0.78f, 0.56f), (0.26f, 0.62f, 0.44f), (0.16f, 0.26f, 0.36f)); break;
    }
    return dna;
}

static AstraWorldPlanetDna SetRgb(in AstraWorldPlanetDna d, (float, float, float) sky, (float, float, float) fog, (float, float, float) water, (float, float, float) primary, (float, float, float) secondary, (float, float, float) deep)
{
    var r = d;
    r.SkyR = sky.Item1; r.SkyG = sky.Item2; r.SkyB = sky.Item3;
    r.FogR = fog.Item1; r.FogG = fog.Item2; r.FogB = fog.Item3;
    r.WaterR = water.Item1; r.WaterG = water.Item2; r.WaterB = water.Item3;
    r.PrimaryR = primary.Item1; r.PrimaryG = primary.Item2; r.PrimaryB = primary.Item3;
    r.SecondaryR = secondary.Item1; r.SecondaryG = secondary.Item2; r.SecondaryB = secondary.Item3;
    r.DeepR = deep.Item1; r.DeepG = deep.Item2; r.DeepB = deep.Item3;
    return r;
}
