using System;
using System.Collections.Generic;
using Godot;

namespace Astra.Audio;

internal static class GodotGeometryExtractor
{
    public static vaudio.Vector ToVaudio(Vector3 v) => new(v.X, v.Y, v.Z);

    public static vaudio.Matrix ToVaudio(Transform3D transform)
    {
        var b = transform.Basis;
        var o = transform.Origin;
        return new vaudio.Matrix(
            b.X.X, b.X.Y, b.X.Z, 0f,
            b.Y.X, b.Y.Y, b.Y.Z, 0f,
            b.Z.X, b.Z.Y, b.Z.Z, 0f,
            o.X, o.Y, o.Z, 1f
        );
    }

    public static Transform3D StripScale(Transform3D transform, out Vector3 scale)
    {
        scale = transform.Basis.Scale;
        return new Transform3D(transform.Basis.Orthonormalized(), transform.Origin);
    }

    public static vaudio.PrismPrimitive CreateBox(
        Vector3 center,
        Vector3 size,
        Basis rotation,
        AstraAudioMaterial material)
    {
        var unscaled = new Transform3D(rotation.Orthonormalized(), center);
        return new vaudio.PrismPrimitive
        {
            size = ToVaudio(new Vector3(MathF.Abs(size.X), MathF.Abs(size.Y), MathF.Abs(size.Z))),
            transform = ToVaudio(unscaled),
            material = AstraAudioMaterialMap.ToVaudio(material),
        };
    }

    public static vaudio.MeshPrimitive? CreateFromTriangleVertices(
        ReadOnlySpan<Vector3> triangleVertices,
        Transform3D transform,
        AstraAudioMaterial material)
    {
        int triCount = triangleVertices.Length / 3;
        if (triCount <= 0)
            return null;

        int vertCount = triCount * 3;
        var list = new List<vaudio.Vector>(vertCount);
        var min = vaudio.Vector.MAX;
        var max = vaudio.Vector.MIN;

        for (int i = 0; i < vertCount; i++)
        {
            Vector3 v = triangleVertices[i];
            var vv = ToVaudio(v);
            list.Add(vv);

            if (vv.X < min.X) min.X = vv.X;
            if (vv.Y < min.Y) min.Y = vv.Y;
            if (vv.Z < min.Z) min.Z = vv.Z;
            if (vv.X > max.X) max.X = vv.X;
            if (vv.Y > max.Y) max.Y = vv.Y;
            if (vv.Z > max.Z) max.Z = vv.Z;
        }

        return new vaudio.MeshPrimitive(
            AstraAudioMaterialMap.ToVaudio(material),
            list,
            min,
            max,
            ToVaudio(transform));
    }

    public static List<vaudio.Primitive> ExtractFromNodeTree(
        Node root,
        AstraAudioMaterial material,
        bool recursive)
    {
        var result = new List<vaudio.Primitive>();
        CollectRecursive(root, material, recursive, result);
        return result;
    }

    private static void CollectRecursive(
        Node node,
        AstraAudioMaterial material,
        bool recursive,
        List<vaudio.Primitive> output)
    {
        if (material != AstraAudioMaterial.Air)
        {
            if (node is CollisionShape3D cs && !cs.Disabled && cs.Shape != null)
            {
                var prim = CreateFromShape(cs.Shape, cs.GlobalTransform, material);
                if (prim != null)
                    output.Add(prim);
            }
            else if (node is MeshInstance3D mi && mi.Mesh != null)
            {
                var prim = CreateFromGodotMesh(mi.Mesh, mi.GlobalTransform, material);
                if (prim != null)
                    output.Add(prim);
            }
        }

        if (!recursive)
            return;

        foreach (Node child in node.GetChildren())
            CollectRecursive(child, material, true, output);
    }

    private static vaudio.Primitive? CreateFromShape(
        Shape3D shape,
        Transform3D globalTransform,
        AstraAudioMaterial material)
    {
        switch (shape)
        {
            case BoxShape3D box:
            {
                var unscaled = StripScale(globalTransform, out var scale);
                var scaledSize = new Vector3(
                    MathF.Abs(box.Size.X * scale.X),
                    MathF.Abs(box.Size.Y * scale.Y),
                    MathF.Abs(box.Size.Z * scale.Z));
                return new vaudio.PrismPrimitive
                {
                    size = ToVaudio(scaledSize),
                    transform = ToVaudio(unscaled),
                    material = AstraAudioMaterialMap.ToVaudio(material),
                };
            }
            case ConcavePolygonShape3D concave:
            {
                Vector3[] faces = concave.GetFaces();
                return faces.Length >= 3
                    ? CreateFromTriangleVertices(faces, globalTransform, material)
                    : null;
            }
            case ConvexPolygonShape3D convex:
            {
                var debugMesh = convex.GetDebugMesh();
                return debugMesh != null
                    ? CreateFromGodotMesh(debugMesh, globalTransform, material)
                    : null;
            }
            case SphereShape3D sphere:
            {
                var unscaled = StripScale(globalTransform, out var scale);
                float maxScale = MathF.Max(MathF.Abs(scale.X), MathF.Max(MathF.Abs(scale.Y), MathF.Abs(scale.Z)));
                return new vaudio.SpherePrimitive
                {
                    radius = sphere.Radius * maxScale,
                    center = ToVaudio(unscaled.Origin),
                    material = AstraAudioMaterialMap.ToVaudio(material),
                };
            }
            case CapsuleShape3D capsule:
            {
                var unscaled = StripScale(globalTransform, out var scale);
                float rScale = MathF.Max(MathF.Abs(scale.X), MathF.Abs(scale.Z));
                float r = capsule.Radius * rScale;
                float h = capsule.Height * MathF.Abs(scale.Y);
                return new vaudio.CapsulePrimitive
                {
                    radius = r,
                    length = MathF.Max(0f, h - 2f * r),
                    transform = ToVaudio(unscaled),
                    material = AstraAudioMaterialMap.ToVaudio(material),
                };
            }
            default:
            {
                var debugMesh = shape.GetDebugMesh();
                return debugMesh != null
                    ? CreateFromGodotMesh(debugMesh, globalTransform, material)
                    : null;
            }
        }
    }

    private static vaudio.MeshPrimitive? CreateFromGodotMesh(
        Mesh mesh,
        Transform3D globalTransform,
        AstraAudioMaterial material)
    {
        var vertices = new List<vaudio.Vector>();
        var min = vaudio.Vector.MAX;
        var max = vaudio.Vector.MIN;
        int surfaceCount = mesh.GetSurfaceCount();
        var arrayMesh = mesh as ArrayMesh;

        for (int surfaceIndex = 0; surfaceIndex < surfaceCount; surfaceIndex++)
        {
            if (arrayMesh != null && arrayMesh.SurfaceGetPrimitiveType(surfaceIndex) != Mesh.PrimitiveType.Triangles)
                continue;

            var arrays = mesh.SurfaceGetArrays(surfaceIndex);
            if (arrays == null || arrays.Count == 0)
                continue;

            var surfaceVerts = arrays[(int)Mesh.ArrayType.Vertex].AsVector3Array();
            if (surfaceVerts == null || surfaceVerts.Length == 0)
                continue;

            Vector3[]? normals = null;
            var normalsVar = arrays[(int)Mesh.ArrayType.Normal];
            if (normalsVar.VariantType != Variant.Type.Nil)
                normals = normalsVar.AsVector3Array();

            var indicesVar = arrays[(int)Mesh.ArrayType.Index];
            if (indicesVar.VariantType == Variant.Type.Nil)
            {
                for (int i = 0; i + 2 < surfaceVerts.Length; i += 3)
                    AddTriangle(vertices, ref min, ref max, normals, i, surfaceVerts[i], surfaceVerts[i + 1], surfaceVerts[i + 2]);
            }
            else
            {
                int[] indices = indicesVar.AsInt32Array();
                for (int i = 0; i + 2 < indices.Length; i += 3)
                {
                    int i0 = indices[i];
                    int i1 = indices[i + 1];
                    int i2 = indices[i + 2];
                    if ((uint)i0 < (uint)surfaceVerts.Length && (uint)i1 < (uint)surfaceVerts.Length && (uint)i2 < (uint)surfaceVerts.Length)
                        AddTriangle(vertices, ref min, ref max, normals, i0, surfaceVerts[i0], surfaceVerts[i1], surfaceVerts[i2]);
                }
            }
        }

        if (vertices.Count == 0)
            return null;

        return new vaudio.MeshPrimitive(
            AstraAudioMaterialMap.ToVaudio(material),
            vertices,
            min,
            max,
            ToVaudio(globalTransform));
    }

    private static void AddTriangle(
        List<vaudio.Vector> outVerts,
        ref vaudio.Vector min,
        ref vaudio.Vector max,
        Vector3[]? normals,
        int normalIndex,
        Vector3 v0,
        Vector3 v1,
        Vector3 v2)
    {
        if (normals != null && normalIndex < normals.Length)
        {
            Vector3 edge1 = v1 - v0;
            Vector3 edge2 = v2 - v0;
            Vector3 calc = edge2.Cross(edge1);
            if (calc.Dot(normals[normalIndex]) < 0f)
                (v1, v2) = (v2, v1);
        }

        AppendVert(outVerts, ref min, ref max, v0);
        AppendVert(outVerts, ref min, ref max, v1);
        AppendVert(outVerts, ref min, ref max, v2);
    }

    private static void AppendVert(List<vaudio.Vector> outVerts, ref vaudio.Vector min, ref vaudio.Vector max, Vector3 v)
    {
        var vv = ToVaudio(v);
        outVerts.Add(vv);
        if (vv.X < min.X) min.X = vv.X;
        if (vv.Y < min.Y) min.Y = vv.Y;
        if (vv.Z < min.Z) min.Z = vv.Z;
        if (vv.X > max.X) max.X = vv.X;
        if (vv.Y > max.Y) max.Y = vv.Y;
        if (vv.Z > max.Z) max.Z = vv.Z;
    }
}
