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

Console.WriteLine("PASS: AstraWorldTests (Discrete Floating-Origin Rebase, Deterministic PCG Scatter, Underground Anti-Xray Points)");
