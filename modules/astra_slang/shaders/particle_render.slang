// Astra Particles Direct-SSBO Graphics Shader (Slang -> SPIR-V 1.5)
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

struct RenderGlobals {
    float4x4 viewProj;
    float3 cameraRight;
    float pad0;
    float3 cameraUp;
    float pad1;
};

ParameterBlock<RenderGlobals> gRender;
StructuredBuffer<ParticleState> gParticles;

struct VSOutput {
    float4 clipPos : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

static const float2 kQuadCorners[6] = {
    float2(-0.5, -0.5), float2(0.5, -0.5), float2(0.5, 0.5),
    float2(-0.5, -0.5), float2(0.5, 0.5), float2(-0.5, 0.5)
};

[shader("vertex")]
VSOutput vertexMain(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID) {
    VSOutput o;
    ParticleState p = gParticles[instanceId];
    if (p.alive == 0u) {
        o.clipPos = float4(0.0, 0.0, -2.0, 1.0);
        o.uv = float2(0.0, 0.0);
        o.color = float4(0.0, 0.0, 0.0, 0.0);
        return o;
    }

    float2 corner = kQuadCorners[vertexId % 6u];
    float3 worldPos = p.position + (gRender.cameraRight * corner.x + gRender.cameraUp * corner.y) * p.size;
    o.clipPos = mul(gRender.viewProj, float4(worldPos, 1.0));
    o.uv = corner + float2(0.5, 0.5);
    o.color = p.color;
    return o;
}

[shader("fragment")]
float4 fragmentMain(VSOutput input) : SV_Target {
    float2 centered = input.uv - float2(0.5, 0.5);
    float dist = length(centered) * 2.0;
    float alpha = saturate(1.0 - dist * dist);
    if (ASTRA_QUALITY_TIER >= 2u) {
        alpha = smoothstep(1.0, 0.0, dist);
    }
    return float4(input.color.rgb, input.color.a * alpha);
}
