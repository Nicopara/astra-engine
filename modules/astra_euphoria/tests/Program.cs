using System;
using System.IO;
using System.Text.Json.Nodes;
using Astra.Animation;
using Astra.Euphoria;
using Astra.Mcp;
using Godot;

static class Program
{
    static int Main()
    {
        int passed = 0, failed = 0;

        void Check(string name, Func<bool> fn)
        {
            try
            {
                if (fn()) { passed++; Console.WriteLine($"[PASS] {name}"); }
                else { failed++; Console.WriteLine($"[FAIL] {name}"); }
            }
            catch (Exception ex)
            {
                failed++;
                Console.WriteLine($"[FAIL] {name}: {ex}");
            }
        }

        Check("Topology21Bodies20Joints", () =>
            EuphoriaRigTopology.Bodies.Length == 21 &&
            EuphoriaRigTopology.Joints.Length == 20 &&
            EuphoriaRigTopology.NativeJointSpecs.Length == 20);

        Check("SwingTwistBatchManaged", () =>
        {
            var inputs = new AstraEuphoriaJointDriveInput[EuphoriaRigTopology.JointCount];
            var outputs = new AstraEuphoriaJointDriveOutput[EuphoriaRigTopology.JointCount];
            for (int j = 0; j < inputs.Length; j++)
            {
                inputs[j] = new AstraEuphoriaJointDriveInput
                {
                    QParent = new AstraEuphoriaQuat(0, 0, 0, 1),
                    QChild = new AstraEuphoriaQuat(0, 0, 0, 1),
                    QBind = new AstraEuphoriaQuat(0, 0, 0, 1),
                    QParentFrame = new AstraEuphoriaQuat(0, 0, 0, 1),
                    DesiredLean1Rad = 0.2f,
                    Strength = 120f,
                    Damping = 12f,
                    SoftLimitThreshold01 = 0.85f
                };
            }
            bool ok = AstraEuphoriaNativeAbi.SolveSwingTwistBatch(
                EuphoriaRigTopology.NativeJointSpecs, inputs, 300f, true, 1f, outputs);
            return ok && outputs[0].AppliedTorqueNm > 0.1f;
        });

        Check("GravityCompAndKinesthetics", () =>
        {
            var masses = new float[EuphoriaRigTopology.BodyCount];
            var pos = new AstraEuphoriaVec3[EuphoriaRigTopology.BodyCount];
            var vel = new AstraEuphoriaVec3[EuphoriaRigTopology.BodyCount];
            for (int i = 0; i < EuphoriaRigTopology.BodyCount; i++)
            {
                masses[i] = EuphoriaRigTopology.Bodies[i].MassKg;
                pos[i] = new AstraEuphoriaVec3(0, 1.0f + i * 0.05f, 0.05f);
                vel[i] = new AstraEuphoriaVec3(0.4f, 0f, 0f);
            }
            var subMass = new float[EuphoriaRigTopology.BodyCount];
            var subCom = new AstraEuphoriaVec3[EuphoriaRigTopology.BodyCount];
            var pivots = new AstraEuphoriaVec3[EuphoriaRigTopology.JointCount];
            var opp = new float[EuphoriaRigTopology.JointCount];
            var compT = new AstraEuphoriaVec3[EuphoriaRigTopology.JointCount];
            for (int j = 0; j < opp.Length; j++) opp[j] = 0.9f;

            bool gc = AstraEuphoriaNativeAbi.SolveGravityComp(
                EuphoriaRigTopology.ParentBodyIndices, masses, pos,
                EuphoriaRigTopology.JointChildBodyIndices, pivots, opp,
                1f, 9.81f, 300f, subMass, subCom, compT);

            bool kin = AstraEuphoriaNativeAbi.ComputeKinesthetics(
                masses, pos, vel, 1.0f, 9.81f, new AstraEuphoriaVec3(0, 0, 0), out var kOut);

            return gc && kin && MathF.Abs(subMass[0] - 77.7f) < 0.1f && kOut.CaptureErrorM > 0.05f;
        });

        Check("AnimationSlerpManaged", () =>
        {
            var prev = new[] { new AstraAnimationTransform(Transform3D.Identity) };
            var curr = new[] { new AstraAnimationTransform(new Transform3D(Basis.Identity, new Vector3(2f, 0f, 0f))) };
            var outP = new AstraAnimationTransform[1];
            var res = AstraAnimationAbi.SlerpPoses(prev, curr, 0.5f, outP);
            return res == AstraAnimationResult.Success && MathF.Abs(outP[0].Origin.X - 1f) < 0.001f;
        });

        Check("BvhRecorderAndMcpRegistry", () =>
        {
            var rec = new EuphoriaBvhRecorder();
            rec.StartRecording(60f);
            var rots = new Quaternion[EuphoriaRigTopology.JointCount];
            for (int j = 0; j < rots.Length; j++) rots[j] = Quaternion.Identity;
            rec.SampleTick(new Vector3(0, 1, 0), Quaternion.Identity, rots, 0.02f);
            string bvh = rec.BuildBvhText();

            var reg = new AstraMcpToolRegistry();
            var tm = new AstraMcpTaskManager();
            AstraEuphoriaMcp.Register(reg, tm);

            bool hasInspect = reg.TryGetOperation("euphoria_inspect_bone_rig", out var inspectTool);
            JsonNode inspectNode = inspectTool!.Handler(new JsonObject());
            var json = inspectNode.AsObject();

            bool hasTask = reg.TryGetOperation("euphoria_export_bvh_task", out var exportTool);
            string tmp = Path.Combine(Path.GetTempPath(), $"astra_euphoria_test_{Guid.NewGuid():N}.bvh");
            string taskOut = exportTool!.Handler(new JsonObject { ["outputPath"] = tmp }).ToJsonString();
            if (File.Exists(tmp)) File.Delete(tmp);

            return bvh.Contains("HIERARCHY") && bvh.Contains("MOTION")
                && hasInspect && json["ok"]!.GetValue<bool>()
                && hasTask && taskOut.Contains("taskId");
        });

        Check("AnimationEuphoriaUnifiedBridge", () =>
        {
            var pos = new System.Numerics.Vector3[4];
            var rot = new System.Numerics.Quaternion[4];
            for (int i = 0; i < 4; i++)
            {
                pos[i] = new System.Numerics.Vector3(0, i * 0.5f, 0);
                rot[i] = System.Numerics.Quaternion.Identity;
            }
            int pub = AstraAnimationEuphoriaBridge.SyncAnimationTargetPose(77, pos, rot);
            var outPos = new System.Numerics.Vector3[4];
            var outRot = new System.Numerics.Quaternion[4];
            var trav = new AstraTraversalKinematicsInput { Mode = (int)AstraTraversalMode.Shootdodge, VelZ = 8f, Dt = 0.016f };
            var kin = AstraAnimationEuphoriaBridge.ComputeTraversalActiveRagdollState(77, in trav, outPos, outRot, out int boneCount);

            AstraAnimationKinematics.SolveTwoBoneIk(
                System.Numerics.Vector3.Zero,
                new System.Numerics.Vector3(0, 0.5f, 0.1f),
                new System.Numerics.Vector3(0, 1.0f, 0),
                new System.Numerics.Vector3(0, 0.8f, 0.4f),
                new System.Numerics.Vector3(0, 0.5f, 1.0f),
                out var mid, out var end);

            return pub == 4 && boneCount == 4 && kin.EuphoriaStiffnessScale < 0.7f && end.Z > 0.35f && mid.Z > 0f;
        });

        Check("AbpGraphAndMcpRoundTrip", () =>
        {
            var bp = AstraAnimBlueprint.CreateDefaultTemplate("TestABP");
            string json = bp.ToJson();
            var bp2 = AstraAnimBlueprint.FromJson(json);
            var rt = new AstraAbpRuntimeInstance(bp2);
            rt.SetParam("speed", 4.5);
            rt.SetParam("isGrounded", 1.0);
            rt.Step(0.016f);

            Span<float> sx = stackalloc float[3] { 0f, 3f, 6f };
            Span<float> sy = stackalloc float[3] { 0f, 0f, 0f };
            Span<float> w = stackalloc float[3];
            AstraAnimGraphEvaluator.EvalBlendSpace2D(sx, sy, 3f, 0f, w);

            var reg = new AstraMcpToolRegistry();
            AstraAbpMcp.Register(reg);
            bool hasAbp = reg.TryGetOperation("abp_get_telemetry", out var telTool);
            string tel = telTool!.Handler(new JsonObject()).ToJsonString();

            return rt.ActiveStates["sm_main"] == "st_move" && w[1] > 0.99f && hasAbp && tel.Contains("blueprintName");
        });

        Console.WriteLine($"ASTRA_EUPHORIA_TEST passed={passed} failed={failed}");
        return failed == 0 ? 0 : 1;
    }
}
