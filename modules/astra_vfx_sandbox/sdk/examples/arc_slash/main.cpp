#include "astra_vfx_sdk.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

static float hash01(uint32_t n) {
	n = (n << 13u) ^ n;
	n = n * (n * n * 15731u + 789221u) + 1376312589u;
	return static_cast<float>(n & 0x7fffffffu) / static_cast<float>(0x7fffffffu);
}

static float smoothstep(float edge0, float edge1, float x) {
	const float denom = edge1 - edge0;
	const float t = std::clamp((x - edge0) / (std::fabs(denom) > 1e-6f ? denom : 1e-6f), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static void simulate_arc_slash(std::vector<AstraVfxParticlePod> &particles, float sim_time, uint32_t seed) {
	const uint32_t total = static_cast<uint32_t>(particles.size());
	const float radius = 1.35f;
	const float speed = 2.2f;
	const float hdr_gain = 2.8f;
	const float cycle = sim_time * speed * 0.45f - std::floor(sim_time * speed * 0.45f);
	const float head_angle = -2.1f + 4.2f * cycle;
	const float trail_span = 1.65f;
	const uint32_t ribbon_count = (total * 3u) / 4u;

	for (uint32_t gid = 0; gid < total; ++gid) {
		AstraVfxParticlePod &p = particles[gid];
		std::memset(&p, 0, sizeof(p));
		p.seed = gid * 747796405u + seed * 2891336453u + 1u;
		const float h0 = hash01(p.seed);
		const float h1 = hash01(p.seed ^ 0x9e3779b9u);

		if (gid < ribbon_count) {
			const float rt = static_cast<float>(gid) / static_cast<float>(std::max(ribbon_count, 1u));
			const float angle = head_angle - rt * trail_span;
			const float r = radius + (h0 - 0.5f) * 0.14f;
			p.pos[0] = std::sin(angle) * r;
			p.pos[1] = std::cos(angle * 0.7f) * 0.25f + (h1 - 0.5f) * 0.08f;
			p.pos[2] = std::cos(angle) * r - radius * 0.4f;
			const float fade = smoothstep(1.0f, 0.05f, rt) * smoothstep(0.0f, 0.12f, cycle) * smoothstep(1.0f, 0.82f, cycle);
			p.color[0] = (0.25f * (1.0f - rt) + 1.0f * rt) * hdr_gain;
			p.color[1] = (0.78f * (1.0f - rt) + 0.42f * rt) * hdr_gain;
			p.color[2] = (1.00f * (1.0f - rt) + 0.12f * rt) * hdr_gain;
			p.color[3] = fade * 0.9f;
			p.size = 0.16f * (1.0f - rt) + 0.08f * rt;
			p.alive = (fade > 0.01f) ? 1u : 0u;
		} else {
			const float st_raw = cycle * 1.4f + h0;
			const float st = st_raw - std::floor(st_raw);
			const float angle = head_angle - h1 * trail_span * 0.75f;
			const float r = radius + st * (0.4f + h0 * 0.6f);
			p.pos[0] = std::sin(angle) * r;
			p.pos[1] = (h1 - 0.5f) * 0.45f + st * 0.35f;
			p.pos[2] = std::cos(angle) * r - radius * 0.4f;
			const float fade = (1.0f - st) * (1.0f - st);
			p.color[0] = 1.0f * hdr_gain * 1.35f;
			p.color[1] = 0.42f * hdr_gain * 1.35f;
			p.color[2] = 0.12f * hdr_gain * 1.35f;
			p.color[3] = fade;
			p.size = 0.08f * (1.0f - 0.5f * st);
			p.alive = (fade > 0.02f) ? 1u : 0u;
		}
	}
}

int main(int argc, char **argv) {
	const AstraVfxCliArgs cfg = AstraVfxCliArgs::parse(argc, argv);
	std::error_code ec;
	fs::create_directories(cfg.out_dir, ec);
	if (ec) {
		std::fprintf(stderr, "Failed to create output directory '%s': %s\n", cfg.out_dir.c_str(), ec.message().c_str());
		return 1;
	}

	std::vector<AstraVfxParticlePod> particles(512);
	std::vector<AstraVfxSoftCanvas> rendered;
	rendered.reserve(cfg.frames);

	const float dt = 1.0f / cfg.fps;
	for (uint32_t f = 0; f < cfg.frames; ++f) {
		const float sim_time = (static_cast<float>(f) + 0.5f) * dt;
		simulate_arc_slash(particles, sim_time, cfg.seed);

		AstraVfxSoftCanvas canvas(cfg.width, cfg.height);
		canvas.clear(0.01f, 0.012f, 0.02f, 0.0f);
		for (const AstraVfxParticlePod &p : particles) {
			canvas.project_and_splat_particle(p, cfg.cam_distance, 0.8726646f, true);
		}

		char fname[64];
		std::snprintf(fname, sizeof(fname), "frame_%04u.ppm", f);
		const fs::path frame_path = fs::path(cfg.out_dir) / fname;
		if (!canvas.write_ppm(frame_path.string())) {
			std::fprintf(stderr, "Failed to write frame '%s'\n", frame_path.string().c_str());
			return 2;
		}
		rendered.push_back(std::move(canvas));
	}

	const fs::path atlas_path = fs::path(cfg.out_dir) / "atlas.ppm";
	if (!AstraVfxSoftCanvas::write_atlas_ppm(atlas_path.string(), rendered, cfg.cols, cfg.rows)) {
		std::fprintf(stderr, "Failed to write atlas '%s'\n", atlas_path.string().c_str());
		return 3;
	}

	const fs::path manifest_path = fs::path(cfg.out_dir) / "manifest.json";
	if (std::FILE *mfp = std::fopen(manifest_path.string().c_str(), "wb")) {
		std::fprintf(
				mfp,
				"{\"effect\":\"arc_slash\",\"frames\":%u,\"width\":%u,\"height\":%u,\"cols\":%u,\"rows\":%u,\"fps\":%.2f,\"atlas\":\"%s\"}\n",
				cfg.frames, cfg.width, cfg.height, cfg.cols, cfg.rows, cfg.fps, atlas_path.filename().string().c_str());
		std::fclose(mfp);
	}

	std::printf("ASTRA_VFX_SDK|effect=arc_slash|frames=%u|size=%ux%u|atlas=%s\n",
			cfg.frames, cfg.width, cfg.height, atlas_path.string().c_str());
	return 0;
}
