// Compile-time layout contract for every exported Astra C ABI struct.
// Keep in sync with devtools/test/astra_abi_layout_audit.py and its size manifest.
#include "../astra_ai/astra_ai_abi.h"
#include "../astra_animation/astra_active_ragdoll_abi.h"
#include "../astra_animation/astra_animation_abi.h"
#include "../astra_atmosphere/astra_atmosphere_abi.h"
#include "../astra_dsp/astra_dsp_abi.h"
#include "../astra_feel/astra_feel_abi.h"
#include "../astra_fire/astra_fire_abi.h"
#include "../astra_horde_nav/astra_horde_nav_abi.h"
#include "../astra_lod/astra_lod_abi.h"
#include "../astra_mcp/astra_mcp_abi.h"
#include "../astra_net/astra_net_abi.h"
#include "../astra_particles/astra_particles_abi.h"
#include "../astra_pcg/astra_pcg_abi.h"
#include "../astra_physx_abi/astra_physx_abi.h"
#include "../astra_ui/astra_ui_abi.h"
#include "../astra_vfx_sandbox/astra_vfx_sandbox_abi.h"
#include "../astra_voxel/astra_voxel_abi.h"
#include "../astra_world/astra_world_abi.h"

static_assert(sizeof(AstraAiUtilityInput) == 20, "AstraAiUtilityInput ABI layout");
static_assert(sizeof(AstraAiStimulus) == 40, "AstraAiStimulus ABI layout");
static_assert(sizeof(AstraAiSensorProfile) == 40, "AstraAiSensorProfile ABI layout");
static_assert(sizeof(AstraAiPerceptResult) == 48, "AstraAiPerceptResult ABI layout");
static_assert(sizeof(AstraAiEqsQuery) == 68, "AstraAiEqsQuery ABI layout");
static_assert(sizeof(AstraAiEqsCandidate) == 16, "AstraAiEqsCandidate ABI layout");
static_assert(sizeof(AstraAiCollectiveState) == 56, "AstraAiCollectiveState ABI layout");
static_assert(sizeof(AstraActiveRagdollJointDesc) == 36, "AstraActiveRagdollJointDesc ABI layout");
static_assert(sizeof(AstraActiveRagdollJointState) == 28, "AstraActiveRagdollJointState ABI layout");
static_assert(sizeof(AstraActiveRagdollCommand) == 24, "AstraActiveRagdollCommand ABI layout");
static_assert(sizeof(AstraActiveRagdollDrive) == 36, "AstraActiveRagdollDrive ABI layout");
static_assert(sizeof(AstraActiveRagdollBalanceSettings) == 36, "AstraActiveRagdollBalanceSettings ABI layout");
static_assert(sizeof(AstraActiveRagdollBalanceState) == 80, "AstraActiveRagdollBalanceState ABI layout");
static_assert(sizeof(AstraActiveRagdollBalanceOutput) == 24, "AstraActiveRagdollBalanceOutput ABI layout");
static_assert(sizeof(AstraAnimationVector3) == 12, "AstraAnimationVector3 ABI layout");
static_assert(sizeof(AstraAnimationQuaternion) == 16, "AstraAnimationQuaternion ABI layout");
static_assert(sizeof(AstraAnimationTransform) == 48, "AstraAnimationTransform ABI layout");
static_assert(sizeof(AstraSpringNodeState) == 52, "AstraSpringNodeState ABI layout");
static_assert(sizeof(AstraTraversalKinematicsInput) == 48, "AstraTraversalKinematicsInput ABI layout");
static_assert(sizeof(AstraTraversalKinematicsOutput) == 24, "AstraTraversalKinematicsOutput ABI layout");
static_assert(sizeof(AstraPlanetAtmoDesc) == 72, "AstraPlanetAtmoDesc ABI layout");
static_assert(sizeof(AstraAtmoSample) == 64, "AstraAtmoSample ABI layout");
static_assert(sizeof(AstraAeroInput) == 36, "AstraAeroInput ABI layout");
static_assert(sizeof(AstraAeroOutput) == 32, "AstraAeroOutput ABI layout");
static_assert(sizeof(AstraDspBubbleParams) == 48, "AstraDspBubbleParams ABI layout");
static_assert(sizeof(AstraDspDoomParams) == 68, "AstraDspDoomParams ABI layout");
static_assert(sizeof(AstraDspToneFilterParams) == 20, "AstraDspToneFilterParams ABI layout");
static_assert(sizeof(AstraDspRenderStats) == 24, "AstraDspRenderStats ABI layout");
static_assert(sizeof(AstraFeelStepOutput) == 64, "AstraFeelStepOutput ABI layout");
static_assert(sizeof(AstraFeelBlastTarget) == 12, "AstraFeelBlastTarget ABI layout");
static_assert(sizeof(AstraFeelBlastImpulse) == 16, "AstraFeelBlastImpulse ABI layout");
static_assert(sizeof(AstraFireTelemetryPod) == 40, "AstraFireTelemetryPod ABI layout");
static_assert(sizeof(AstraHordeFlowInfo) == 32, "AstraHordeFlowInfo ABI layout");
static_assert(sizeof(AstraHordeChannelInfo) == 40, "AstraHordeChannelInfo ABI layout");
static_assert(sizeof(AstraHordeAgentStepIn) == 80, "AstraHordeAgentStepIn ABI layout");
static_assert(sizeof(AstraHordeAgentStepOut) == 48, "AstraHordeAgentStepOut ABI layout");
static_assert(sizeof(AstraLodEvalInput) == 24, "AstraLodEvalInput ABI layout");
static_assert(sizeof(AstraLodEvalOutput) == 16, "AstraLodEvalOutput ABI layout");
static_assert(sizeof(AstraLodEvalParams) == 48, "AstraLodEvalParams ABI layout");
static_assert(sizeof(AstraLodBudgetParams) == 40, "AstraLodBudgetParams ABI layout");
static_assert(sizeof(AstraLodBudgetState) == 20, "AstraLodBudgetState ABI layout");
static_assert(sizeof(AstraImpostorPackInput) == 36, "AstraImpostorPackInput ABI layout");
static_assert(sizeof(AstraImpostorPackParams) == 108, "AstraImpostorPackParams ABI layout");
static_assert(sizeof(AstraGroundSnapInput) == 28, "AstraGroundSnapInput ABI layout");
static_assert(sizeof(AstraGroundSnapOutput) == 28, "AstraGroundSnapOutput ABI layout");
static_assert(sizeof(AstraMcpTelemetrySnapshot) == 120, "AstraMcpTelemetrySnapshot ABI layout");
static_assert(sizeof(AstraMcpClassHistogramEntry) == 72, "AstraMcpClassHistogramEntry ABI layout");
static_assert(sizeof(AstraMcpViewportCaptureInfo) == 24, "AstraMcpViewportCaptureInfo ABI layout");
static_assert(sizeof(AstraParticlesTelemetryPod) == 88, "AstraParticlesTelemetryPod ABI layout");
static_assert(sizeof(AstraParticlesEmitterAuditPod) == 144, "AstraParticlesEmitterAuditPod ABI layout");
static_assert(sizeof(AstraPcgSurfaceSample) == 48, "AstraPcgSurfaceSample ABI layout");
static_assert(sizeof(AstraPcgLayerRule) == 60, "AstraPcgLayerRule ABI layout");
static_assert(sizeof(AstraPcgOutputPoint) == 56, "AstraPcgOutputPoint ABI layout");
static_assert(sizeof(ArchVec3) == 12, "ArchVec3 ABI layout");
static_assert(sizeof(ArchQuat) == 16, "ArchQuat ABI layout");
static_assert(sizeof(AstraRayQuery) == 40, "AstraRayQuery ABI layout");
static_assert(sizeof(AstraRayHitResult) == 36, "AstraRayHitResult ABI layout");
static_assert(sizeof(AstraGodotRayHit) == 60, "AstraGodotRayHit ABI layout");
static_assert(sizeof(AstraJointDriveCmd) == 36, "AstraJointDriveCmd ABI layout");
static_assert(sizeof(AstraBodyStateSnapshot) == 60, "AstraBodyStateSnapshot ABI layout");
static_assert(sizeof(AstraArticulationLinkDesc) == 192, "AstraArticulationLinkDesc ABI layout");
static_assert(sizeof(AstraUIColor) == 16, "AstraUIColor ABI layout");
static_assert(sizeof(AstraUIValue) == 8, "AstraUIValue ABI layout");
static_assert(sizeof(AstraUIStyle) == 620, "AstraUIStyle ABI layout");
static_assert(sizeof(AstraUILayoutRect) == 32, "AstraUILayoutRect ABI layout");
static_assert(sizeof(AstraUIEvent) == 48, "AstraUIEvent ABI layout");
static_assert(sizeof(AstraVfxSandboxTelemetryPod) == 64, "AstraVfxSandboxTelemetryPod ABI layout");
static_assert(sizeof(AstraVfxSandboxBakeConfigPod) == 48, "AstraVfxSandboxBakeConfigPod ABI layout");
static_assert(sizeof(AstraVoxelPlanetDesc) == 56, "AstraVoxelPlanetDesc ABI layout");
static_assert(sizeof(AstraVoxelPlanetExDesc) == 104, "AstraVoxelPlanetExDesc ABI layout");
static_assert(sizeof(AstraVoxelBodyShapeDesc) == 16, "AstraVoxelBodyShapeDesc ABI layout");
static_assert(sizeof(AstraVoxelEditOp) == 48, "AstraVoxelEditOp ABI layout");
static_assert(sizeof(AstraVoxelChunkKey) == 32, "AstraVoxelChunkKey ABI layout");
static_assert(sizeof(AstraVoxelCapsuleEditOp) == 72, "AstraVoxelCapsuleEditOp ABI layout");
static_assert(sizeof(AstraVoxelBoxEditOp) == 72, "AstraVoxelBoxEditOp ABI layout");
static_assert(sizeof(AstraVoxelHeightfieldChunkDesc) == 80, "AstraVoxelHeightfieldChunkDesc ABI layout");
static_assert(sizeof(AstraVoxelVertex) == 48, "AstraVoxelVertex ABI layout");
static_assert(sizeof(AstraVoxelGrassInstance) == 36, "AstraVoxelGrassInstance ABI layout");
static_assert(sizeof(AstraVoxelWaterCell) == 16, "AstraVoxelWaterCell ABI layout");
static_assert(sizeof(AstraVoxelTerrainColumnsDesc) == 120, "AstraVoxelTerrainColumnsDesc ABI layout");
static_assert(sizeof(AstraWorldSectorCoord) == 24, "AstraWorldSectorCoord ABI layout");
static_assert(sizeof(AstraWorldRebaseResult) == 48, "AstraWorldRebaseResult ABI layout");
static_assert(sizeof(AstraWorldPcgPoint) == 40, "AstraWorldPcgPoint ABI layout");
static_assert(sizeof(AstraWorldPlanetAddress) == 32, "AstraWorldPlanetAddress ABI layout");
static_assert(sizeof(AstraWorldPlanetGenProfile) == 32, "AstraWorldPlanetGenProfile ABI layout");
static_assert(sizeof(AstraWorldPlanetDna) == 144, "AstraWorldPlanetDna ABI layout");
static_assert(sizeof(AstraWorldGalaxyProfile) == 48, "AstraWorldGalaxyProfile ABI layout");
static_assert(sizeof(AstraWorldStarSummary) == 88, "AstraWorldStarSummary ABI layout");
