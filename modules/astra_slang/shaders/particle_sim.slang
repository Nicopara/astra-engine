// Astra Particles GPU Compute Simulation Shader (Slang -> SPIR-V 1.5)
// Link-time constant specialized per Quality Tier (0=Low, 1=Medium, 2=High, 3=Epic).
extern static const uint ASTRA_QUALITY_TIER;

struct ParticleState {
    float3 position;
    float age;
    float3 velocity;
    float lifetime;
    float4 color;
    float size;
    uint alive;
    uint seed;
    float pad;
};

struct DrawIndirectArgs {
    uint vertexCount;
    uint instanceCount;
    uint firstVertex;
    uint firstInstance;
};

struct ParticleSimParams {
    float deltaTime;
    float simTime;
    uint maxParticles;
    float gravityScale;
    float3 gravity;
    float windScale;
    float3 globalWind;
    float drag;
    float turbulenceStrength;
    float turbulenceFreq;
    float collisionPlaneY;
    float collisionBounce;
    float4 colorStart;
    float4 colorEnd;
    float sizeStart;
    float sizeEnd;
    float2 pad;
};

ParameterBlock<ParticleSimParams> gSim;
RWStructuredBuffer<ParticleState> gParticles;
RWStructuredBuffer<DrawIndirectArgs> gIndirect;

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint3 dtid : SV_DispatchThreadID) {
    uint idx = dtid.x;
    if (idx >= gSim.maxParticles) {
        return;
    }

    ParticleState p = gParticles[idx];
    if (p.alive == 0u) {
        return;
    }

    p.age += gSim.deltaTime;
    if (p.age >= p.lifetime) {
        p.alive = 0u;
        gParticles[idx] = p;
        return;
    }

    float3 acc = gSim.gravity * gSim.gravityScale;
    acc += (gSim.globalWind * gSim.windScale - p.velocity) * 0.5f;

    // Quality-tier specialized turbulence: compiled out completely on Low (0).
    if (ASTRA_QUALITY_TIER >= 1u) {
        float phase = gSim.simTime * 1.7f;
        acc.x += sin(p.position.y * gSim.turbulenceFreq + phase) * gSim.turbulenceStrength;
        acc.y += cos(p.position.z * gSim.turbulenceFreq - phase) * gSim.turbulenceStrength;
        if (ASTRA_QUALITY_TIER >= 2u) {
            acc.z += sin(p.position.x * gSim.turbulenceFreq + phase * 0.7f) * gSim.turbulenceStrength;
        }
    }

    acc -= p.velocity * gSim.drag;
    p.velocity += acc * gSim.deltaTime;
    p.position += p.velocity * gSim.deltaTime;

    if (p.position.y <= gSim.collisionPlaneY) {
        p.position.y = gSim.collisionPlaneY;
        if (p.velocity.y < 0.0f) {
            p.velocity.y = -p.velocity.y * gSim.collisionBounce;
        }
    }

    float t = saturate(p.age / max(0.001f, p.lifetime));
    p.color = lerp(gSim.colorStart, gSim.colorEnd, t);
    p.size = lerp(gSim.sizeStart, gSim.sizeEnd, t);

    gParticles[idx] = p;
    InterlockedAdd(gIndirect[0].instanceCount, 1u);
}
