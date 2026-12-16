#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// Zero-dependency engine-agnostic SDK for out-of-process headless C++ VFX iteration.
// POD structs match the exact std140/std430 GPU contract used by Ad Astra's RenderingDevice runner.

struct AstraVfxParticlePod {
	float pos[3];
	float age;
	float vel[3];
	float lifetime;
	float color[4];
	float size;
	float rotation;
	uint32_t alive;
	uint32_t seed;
};
static_assert(sizeof(AstraVfxParticlePod) == 64, "AstraVfxParticlePod must be 64 bytes");

struct AstraVfxFrameUniformsPod {
	float view_proj[16];
	float inv_view_proj[16];
	float camera_pos[4];      // xyz + z_near
	float camera_right[4];    // xyz + z_far
	float camera_up[4];       // xyz + soft_depth_fade
	float instance_xform[12]; // 3 affine rows (basis + origin)
	float wind_and_time[4];   // wind.xyz + sim_time
	float delta_and_res[4];   // dt, inv_w, inv_h, frame_index
	float user_params[4][4];  // 4x custom vec4 parameters
};
static_assert(sizeof(AstraVfxFrameUniformsPod) == 320, "AstraVfxFrameUniformsPod must be 320 bytes");

struct AstraVfxCliArgs {
	uint32_t frames = 16;
	uint32_t width = 256;
	uint32_t height = 256;
	uint32_t cols = 4;
	uint32_t rows = 4;
	uint32_t seed = 1;
	float fps = 30.0f;
	float cam_distance = 3.5f;
	float cam_pitch_deg = 15.0f;
	std::string out_dir = "./vfx_out";

	static AstraVfxCliArgs parse(int argc, char **argv) {
		AstraVfxCliArgs cfg;
		for (int i = 1; i < argc; ++i) {
			const char *arg = argv[i];
			auto next_str = [&](const char *&val) -> bool {
				if (i + 1 < argc) {
					val = argv[++i];
					return true;
				}
				return false;
			};
			const char *val = nullptr;
			if (std::strcmp(arg, "--frames") == 0 && next_str(val)) {
				cfg.frames = static_cast<uint32_t>(std::max(1L, std::strtol(val, nullptr, 10)));
			} else if (std::strcmp(arg, "--size") == 0 && next_str(val)) {
				uint32_t sz = static_cast<uint32_t>(std::max(16L, std::strtol(val, nullptr, 10)));
				cfg.width = sz;
				cfg.height = sz;
			} else if (std::strcmp(arg, "--width") == 0 && next_str(val)) {
				cfg.width = static_cast<uint32_t>(std::max(16L, std::strtol(val, nullptr, 10)));
			} else if (std::strcmp(arg, "--height") == 0 && next_str(val)) {
				cfg.height = static_cast<uint32_t>(std::max(16L, std::strtol(val, nullptr, 10)));
			} else if (std::strcmp(arg, "--cols") == 0 && next_str(val)) {
				cfg.cols = static_cast<uint32_t>(std::max(1L, std::strtol(val, nullptr, 10)));
			} else if (std::strcmp(arg, "--rows") == 0 && next_str(val)) {
				cfg.rows = static_cast<uint32_t>(std::max(1L, std::strtol(val, nullptr, 10)));
			} else if (std::strcmp(arg, "--seed") == 0 && next_str(val)) {
				cfg.seed = static_cast<uint32_t>(std::strtoul(val, nullptr, 10));
			} else if (std::strcmp(arg, "--fps") == 0 && next_str(val)) {
				cfg.fps = std::max(1.0f, std::strtof(val, nullptr));
			} else if (std::strcmp(arg, "--cam-dist") == 0 && next_str(val)) {
				cfg.cam_distance = std::max(0.25f, std::strtof(val, nullptr));
			} else if (std::strcmp(arg, "--cam-pitch") == 0 && next_str(val)) {
				cfg.cam_pitch_deg = std::strtof(val, nullptr);
			} else if (std::strcmp(arg, "--out") == 0 && next_str(val)) {
				cfg.out_dir = val;
			}
		}
		if (cfg.cols * cfg.rows < cfg.frames) {
			cfg.cols = static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(cfg.frames))));
			cfg.rows = (cfg.frames + cfg.cols - 1u) / cfg.cols;
		}
		return cfg;
	}
};

class AstraVfxSoftCanvas {
private:
	uint32_t width = 0;
	uint32_t height = 0;
	std::vector<float> hdr_rgba;

	static inline uint8_t aces_tonemap_u8(float x) {
		if (x <= 0.0f) {
			return 0;
		}
		const float a = 2.51f;
		const float b = 0.03f;
		const float c = 2.43f;
		const float d = 0.59f;
		const float e = 0.14f;
		float mapped = (x * (a * x + b)) / (x * (c * x + d) + e);
		mapped = std::clamp(mapped, 0.0f, 1.0f);
		const float srgb = std::pow(mapped, 1.0f / 2.2f);
		return static_cast<uint8_t>(std::clamp(srgb * 255.0f + 0.5f, 0.0f, 255.0f));
	}

public:
	AstraVfxSoftCanvas() = default;
	AstraVfxSoftCanvas(uint32_t p_w, uint32_t p_h) { resize(p_w, p_h); }

	void resize(uint32_t p_w, uint32_t p_h) {
		width = p_w;
		height = p_h;
		hdr_rgba.assign(static_cast<size_t>(width) * height * 4u, 0.0f);
	}

	void clear(float r = 0.0f, float g = 0.0f, float b = 0.0f, float a = 0.0f) {
		for (size_t i = 0; i < hdr_rgba.size(); i += 4) {
			hdr_rgba[i + 0] = r;
			hdr_rgba[i + 1] = g;
			hdr_rgba[i + 2] = b;
			hdr_rgba[i + 3] = a;
		}
	}

	uint32_t get_width() const { return width; }
	uint32_t get_height() const { return height; }
	const std::vector<float> &get_hdr_pixels() const { return hdr_rgba; }

	void splat_disc(float cx, float cy, float radius_px, float r, float g, float b, float a, bool additive = true) {
		if (width == 0 || height == 0 || radius_px <= 0.05f || a <= 0.0f) {
			return;
		}
		const int x0 = std::max(0, static_cast<int>(std::floor(cx - radius_px)));
		const int y0 = std::max(0, static_cast<int>(std::floor(cy - radius_px)));
		const int x1 = std::min(static_cast<int>(width) - 1, static_cast<int>(std::ceil(cx + radius_px)));
		const int y1 = std::min(static_cast<int>(height) - 1, static_cast<int>(std::ceil(cy + radius_px)));
		const float inv_r = 1.0f / radius_px;

		for (int y = y0; y <= y1; ++y) {
			for (int x = x0; x <= x1; ++x) {
				const float dx = (static_cast<float>(x) + 0.5f - cx) * inv_r;
				const float dy = (static_cast<float>(y) + 0.5f - cy) * inv_r;
				const float dist2 = dx * dx + dy * dy;
				if (dist2 >= 1.0f) {
					continue;
				}
				const float falloff = (1.0f - dist2);
				const float w = falloff * falloff * a;
				const size_t idx = (static_cast<size_t>(y) * width + static_cast<size_t>(x)) * 4u;
				if (additive) {
					hdr_rgba[idx + 0] += r * w;
					hdr_rgba[idx + 1] += g * w;
					hdr_rgba[idx + 2] += b * w;
					hdr_rgba[idx + 3] = std::min(1.0f, hdr_rgba[idx + 3] + w);
				} else {
					const float inv_w = 1.0f - std::clamp(w, 0.0f, 1.0f);
					hdr_rgba[idx + 0] = hdr_rgba[idx + 0] * inv_w + r * w;
					hdr_rgba[idx + 1] = hdr_rgba[idx + 1] * inv_w + g * w;
					hdr_rgba[idx + 2] = hdr_rgba[idx + 2] * inv_w + b * w;
					hdr_rgba[idx + 3] = std::min(1.0f, hdr_rgba[idx + 3] * inv_w + w);
				}
			}
		}
	}

	void project_and_splat_particle(const AstraVfxParticlePod &p, float cam_dist, float fov_y_rad, bool additive = true) {
		if (p.alive == 0u || p.size <= 0.0f) {
			return;
		}
		const float view_z = cam_dist - p.pos[2];
		if (view_z <= 0.05f) {
			return;
		}
		const float f = 1.0f / std::tan(fov_y_rad * 0.5f);
		const float aspect = (height > 0) ? (static_cast<float>(width) / static_cast<float>(height)) : 1.0f;
		const float ndc_x = (p.pos[0] * f / aspect) / view_z;
		const float ndc_y = (-p.pos[1] * f) / view_z;
		const float sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(width);
		const float sy = (ndc_y * 0.5f + 0.5f) * static_cast<float>(height);
		const float radius_px = (p.size * 0.5f * f / view_z) * static_cast<float>(height);
		splat_disc(sx, sy, std::max(0.75f, radius_px), p.color[0], p.color[1], p.color[2], p.color[3], additive);
	}

	std::vector<uint8_t> to_tonemapped_rgb() const {
		std::vector<uint8_t> out(static_cast<size_t>(width) * height * 3u, 0);
		for (size_t i = 0, j = 0; i < hdr_rgba.size(); i += 4, j += 3) {
			out[j + 0] = aces_tonemap_u8(hdr_rgba[i + 0]);
			out[j + 1] = aces_tonemap_u8(hdr_rgba[i + 1]);
			out[j + 2] = aces_tonemap_u8(hdr_rgba[i + 2]);
		}
		return out;
	}

	bool write_ppm(const std::string &path) const {
		std::FILE *fp = std::fopen(path.c_str(), "wb");
		if (!fp) {
			return false;
		}
		std::fprintf(fp, "P6\n%u %u\n255\n", width, height);
		const std::vector<uint8_t> rgb = to_tonemapped_rgb();
		const size_t written = std::fwrite(rgb.data(), 1, rgb.size(), fp);
		std::fclose(fp);
		return written == rgb.size();
	}

	bool write_raw_rgba32f(const std::string &path) const {
		std::FILE *fp = std::fopen(path.c_str(), "wb");
		if (!fp) {
			return false;
		}
		const size_t written = std::fwrite(hdr_rgba.data(), sizeof(float), hdr_rgba.size(), fp);
		std::fclose(fp);
		return written == hdr_rgba.size();
	}

	static bool write_atlas_ppm(const std::string &path, const std::vector<AstraVfxSoftCanvas> &frames, uint32_t cols, uint32_t rows) {
		if (frames.empty() || cols == 0 || rows == 0) {
			return false;
		}
		const uint32_t fw = frames[0].get_width();
		const uint32_t fh = frames[0].get_height();
		const uint32_t aw = fw * cols;
		const uint32_t ah = fh * rows;
		std::vector<uint8_t> atlas(static_cast<size_t>(aw) * ah * 3u, 0);

		for (uint32_t idx = 0; idx < static_cast<uint32_t>(frames.size()) && idx < cols * rows; ++idx) {
			const uint32_t cx = idx % cols;
			const uint32_t cy = idx / cols;
			const std::vector<uint8_t> rgb = frames[idx].to_tonemapped_rgb();
			for (uint32_t y = 0; y < fh; ++y) {
				const size_t src_off = static_cast<size_t>(y) * fw * 3u;
				const size_t dst_off = (static_cast<size_t>(cy * fh + y) * aw + static_cast<size_t>(cx * fw)) * 3u;
				std::memcpy(&atlas[dst_off], &rgb[src_off], static_cast<size_t>(fw) * 3u);
			}
		}

		std::FILE *fp = std::fopen(path.c_str(), "wb");
		if (!fp) {
			return false;
		}
		std::fprintf(fp, "P6\n%u %u\n255\n", aw, ah);
		const size_t written = std::fwrite(atlas.data(), 1, atlas.size(), fp);
		std::fclose(fp);
		return written == atlas.size();
	}
};
