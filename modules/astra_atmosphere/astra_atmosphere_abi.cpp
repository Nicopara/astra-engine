#include "astra_atmosphere_abi.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace {

constexpr float R_GAS = 8.3144626f;

struct PlanetState {
	int64_t id = 0;
	AstraPlanetAtmoDesc desc{};
};

std::unordered_map<int64_t, PlanetState> g_planets;
int64_t g_next_planet_id = 1;

// Piecewise US Standard Atmosphere 1976 temperature & pressure profile (scaled to planet surface T0/P0/g)
void eval_isa_profile(
		float h_m,
		float atmo_h_m,
		float p0_pa,
		float t0_k,
		float g0,
		float molar_mass,
		float gamma,
		float &out_p,
		float &out_rho,
		float &out_t,
		float &out_c) {
	if (p0_pa <= 0.001f || atmo_h_m <= 1.0f || h_m >= atmo_h_m) {
		out_p = 0.0f;
		out_rho = 0.0f;
		out_t = 2.7f;
		out_c = 0.0f;
		return;
	}

	float h = std::max(0.0f, h_m);
	// Normalize altitude to Earth 100 km scale so custom-thickness planets preserve realistic layers
	float h_eq = h * (100000.0f / std::max(atmo_h_m, 1000.0f));
	float r_spec = R_GAS / std::max(0.002f, molar_mass);
	float t_scale = t0_k / 288.15f;

	// Layer breakpoints (m): 0, 11k, 20k, 32k, 47k, 51k, 71k, 84.852k
	const float hb[7] = { 0.0f, 11000.0f, 20000.0f, 32000.0f, 47000.0f, 51000.0f, 71000.0f };
	const float tb_earth[7] = { 288.15f, 216.65f, 216.65f, 228.65f, 270.65f, 270.65f, 214.65f };
	const float lapse[7] = { -0.0065f, 0.0f, 0.001f, 0.0028f, 0.0f, -0.0028f, -0.002f };

	int layer = 0;
	for (int i = 6; i >= 0; --i) {
		if (h_eq >= hb[i]) {
			layer = i;
			break;
		}
	}

	float p = p0_pa;
	for (int i = 0; i <= layer; ++i) {
		float h_top = (i == layer) ? std::min(h_eq, 86000.0f) : hb[i + 1];
		float dh = std::max(0.0f, h_top - hb[i]) * (atmo_h_m / 100000.0f);
		float ti = tb_earth[i] * t_scale;
		float li = lapse[i] * t_scale * (100000.0f / std::max(atmo_h_m, 1000.0f));
		if (std::abs(li) < 1e-6f) {
			p *= std::exp((-g0 * dh) / std::max(1.0f, r_spec * ti));
		} else {
			float t_next = std::max(120.0f, ti + li * dh);
			float exp_pow = -g0 / (r_spec * li);
			p *= std::pow(t_next / std::max(1.0f, ti), exp_pow);
		}
	}

	float dh_cur = std::max(0.0f, std::min(h_eq, 86000.0f) - hb[layer]) * (atmo_h_m / 100000.0f);
	float t_cur = std::max(120.0f, (tb_earth[layer] + lapse[layer] * dh_cur * (100000.0f / std::max(atmo_h_m, 1000.0f))) * t_scale);

	// Thermosphere exponential tail above 86 km equivalent
	if (h_eq > 86000.0f) {
		float tail_km = (h - 0.86f * atmo_h_m) / 1000.0f;
		p *= std::exp(-std::max(0.0f, tail_km) / 6.5f);
		t_cur = std::min(1200.0f, t_cur + tail_km * 18.0f);
	}

	out_p = p;
	out_t = t_cur;
	out_rho = p / std::max(1.0f, r_spec * t_cur);
	out_c = std::sqrt(std::max(1.0f, gamma * r_spec * t_cur));
}

bool find_dominant_planet(float wx, float wy, float wz, const PlanetState *&out_planet, float &out_alt, float &out_ux, float &out_uy, float &out_uz) {
	out_planet = nullptr;
	float best_score = 1e30f;
	for (const auto &kv : g_planets) {
		const PlanetState &p = kv.second;
		float dx = wx - p.desc.center_x;
		float dy = wy - p.desc.center_y;
		float dz = wz - p.desc.center_z;
		float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		float alt = dist - p.desc.radius_m;
		if (alt < best_score) {
			best_score = alt;
			out_planet = &p;
			out_alt = alt;
			if (dist > 0.001f) {
				out_ux = dx / dist;
				out_uy = dy / dist;
				out_uz = dz / dist;
			} else {
				out_ux = 0.0f;
				out_uy = 1.0f;
				out_uz = 0.0f;
			}
		}
	}
	return out_planet != nullptr;
}

} // namespace

int32_t ASTRA_ATMO_CALL astra_atmo_abi_version(void) {
	return 1;
}

void ASTRA_ATMO_CALL astra_atmo_desc_preset(int32_t preset, AstraPlanetAtmoDesc *out_desc) {
	if (!out_desc) return;
	std::memset(out_desc, 0, sizeof(AstraPlanetAtmoDesc));
	out_desc->rot_axis_y = 1.0f;
	out_desc->preset = preset;
	switch (preset) {
		case ASTRA_ATMO_MARS:
			out_desc->radius_m = 3389500.0f;
			out_desc->atmo_thickness_m = 80000.0f;
			out_desc->surface_pressure_pa = 610.0f;
			out_desc->surface_temp_k = 210.0f;
			out_desc->surface_gravity_mps2 = 3.721f;
			out_desc->molar_mass_kg_mol = 0.04334f;
			out_desc->adiabatic_gamma = 1.30f;
			out_desc->rayleigh_scale = 0.35f;
			out_desc->mie_haze = 2.8f;
			out_desc->ozone_strength = 0.05f;
			out_desc->equatorial_wind_mps = 22.0f;
			break;
		case ASTRA_ATMO_TITAN:
			out_desc->radius_m = 2574700.0f;
			out_desc->atmo_thickness_m = 200000.0f;
			out_desc->surface_pressure_pa = 146700.0f;
			out_desc->surface_temp_k = 93.7f;
			out_desc->surface_gravity_mps2 = 1.352f;
			out_desc->molar_mass_kg_mol = 0.0280f;
			out_desc->adiabatic_gamma = 1.40f;
			out_desc->rayleigh_scale = 0.85f;
			out_desc->mie_haze = 4.5f;
			out_desc->ozone_strength = 0.25f;
			out_desc->equatorial_wind_mps = 35.0f;
			break;
		case ASTRA_ATMO_MOON:
			out_desc->radius_m = 1737400.0f;
			out_desc->atmo_thickness_m = 0.0f;
			out_desc->surface_pressure_pa = 0.0f;
			out_desc->surface_temp_k = 250.0f;
			out_desc->surface_gravity_mps2 = 1.62f;
			out_desc->molar_mass_kg_mol = 0.02896f;
			out_desc->adiabatic_gamma = 1.40f;
			break;
		default: // ASTRA_ATMO_EARTH
			out_desc->radius_m = 6371000.0f;
			out_desc->atmo_thickness_m = 100000.0f;
			out_desc->surface_pressure_pa = 101325.0f;
			out_desc->surface_temp_k = 288.15f;
			out_desc->surface_gravity_mps2 = 9.80665f;
			out_desc->molar_mass_kg_mol = 0.0289644f;
			out_desc->adiabatic_gamma = 1.40f;
			out_desc->rayleigh_scale = 1.0f;
			out_desc->mie_haze = 1.0f;
			out_desc->ozone_strength = 1.0f;
			out_desc->equatorial_wind_mps = 12.0f;
			break;
	}
}

int64_t ASTRA_ATMO_CALL astra_atmo_create_planet(const AstraPlanetAtmoDesc *desc) {
	if (!desc) return 0;
	int64_t id = g_next_planet_id++;
	g_planets[id] = PlanetState{ id, *desc };
	return id;
}

void ASTRA_ATMO_CALL astra_atmo_update_planet(int64_t planet_id, const AstraPlanetAtmoDesc *desc) {
	if (!desc) return;
	auto it = g_planets.find(planet_id);
	if (it != g_planets.end()) {
		it->second.desc = *desc;
	}
}

void ASTRA_ATMO_CALL astra_atmo_destroy_planet(int64_t planet_id) {
	g_planets.erase(planet_id);
}

void ASTRA_ATMO_CALL astra_atmo_clear_planets(void) {
	g_planets.clear();
}

int32_t ASTRA_ATMO_CALL astra_atmo_sample_point(
		float world_x,
		float world_y,
		float world_z,
		AstraAtmoSample *out_sample) {
	if (!out_sample) return 0;
	std::memset(out_sample, 0, sizeof(AstraAtmoSample));

	const PlanetState *planet = nullptr;
	float alt = 0.0f, ux = 0.0f, uy = 1.0f, uz = 0.0f;
	if (!find_dominant_planet(world_x, world_y, world_z, planet, alt, ux, uy, uz)) {
		return 0;
	}

	out_sample->planet_id = planet->id;
	out_sample->altitude_m = alt;
	out_sample->up_x = ux;
	out_sample->up_y = uy;
	out_sample->up_z = uz;

	const AstraPlanetAtmoDesc &d = planet->desc;
	eval_isa_profile(
			alt, d.atmo_thickness_m, d.surface_pressure_pa, d.surface_temp_k,
			d.surface_gravity_mps2, d.molar_mass_kg_mol, d.adiabatic_gamma,
			out_sample->pressure_pa, out_sample->density_kg_m3,
			out_sample->temperature_k, out_sample->speed_of_sound_mps);

	// 3D Spherical tangent jet-stream / Coriolis wind: cross(rot_axis, radial_up)
	float ax = d.rot_axis_x, ay = d.rot_axis_y, az = d.rot_axis_z;
	float alen = std::sqrt(ax * ax + ay * ay + az * az);
	if (alen > 0.001f) {
		ax /= alen;
		ay /= alen;
		az /= alen;
	} else {
		ax = 0.0f;
		ay = 1.0f;
		az = 0.0f;
	}
	float tx = ay * uz - az * uy;
	float ty = az * ux - ax * uz;
	float tz = ax * uy - ay * ux;
	float alt_km = std::max(0.0f, alt * 0.001f);
	// Peak jet-stream around tropopause (~10-14 km)
	float jet_boost = 1.0f + 2.2f * std::exp(-std::pow((alt_km - 11.5f) / 6.0f, 2.0f));
	float atmo_fade = (d.atmo_thickness_m > 1.0f) ? std::clamp(1.0f - alt / d.atmo_thickness_m, 0.0f, 1.0f) : 0.0f;
	float w_mag = d.equatorial_wind_mps * jet_boost * atmo_fade;
	out_sample->wind_x = tx * w_mag;
	out_sample->wind_y = ty * w_mag;
	out_sample->wind_z = tz * w_mag;

	// Optical scattering densities (Hillaire 2020 scale heights)
	float h_km = std::max(0.0f, alt_km);
	out_sample->rayleigh_density = std::exp(-h_km / 8.0f) * d.rayleigh_scale * atmo_fade;
	out_sample->mie_density = std::exp(-h_km / 1.2f) * d.mie_haze * atmo_fade;
	out_sample->ozone_density = std::max(0.0f, 1.0f - std::abs(h_km - 25.0f) / 15.0f) * d.ozone_strength * atmo_fade;
	return 1;
}

void ASTRA_ATMO_CALL astra_atmo_compute_aero_batch(
		const AstraAeroInput *inputs,
		AstraAeroOutput *outputs,
		int32_t count) {
	if (!inputs || !outputs || count <= 0) return;

	for (int32_t i = 0; i < count; ++i) {
		const AstraAeroInput &in = inputs[i];
		AstraAeroOutput &out = outputs[i];
		std::memset(&out, 0, sizeof(AstraAeroOutput));

		AstraAtmoSample s{};
		if (!astra_atmo_sample_point(in.pos_x, in.pos_y, in.pos_z, &s)) {
			continue;
		}
		out.altitude_m = s.altitude_m;
		if (s.density_kg_m3 <= 1e-8f) {
			continue;
		}

		float rvx = in.vel_x - s.wind_x;
		float rvy = in.vel_y - s.wind_y;
		float rvz = in.vel_z - s.wind_z;
		float v2 = rvx * rvx + rvy * rvy + rvz * rvz;
		float speed = std::sqrt(v2);

		float q = 0.5f * s.density_kg_m3 * v2;
		out.dynamic_pressure_pa = q;
		out.mach_number = (s.speed_of_sound_mps > 1.0f) ? (speed / s.speed_of_sound_mps) : 0.0f;

		if (speed > 0.001f) {
			float drag_mag = q * std::max(0.0f, in.drag_coeff) * std::max(0.0f, in.area_m2);
			out.drag_x = -(rvx / speed) * drag_mag;
			out.drag_y = -(rvy / speed) * drag_mag;
			out.drag_z = -(rvz / speed) * drag_mag;
		}

		// Sutton-Graves convective re-entry heating: q_dot = k * sqrt(rho / R_n) * v^3
		float rn = std::max(0.05f, in.nose_radius_m);
		float heat_flux = 1.7415e-4f * std::sqrt(s.density_kg_m3 / rn) * (speed * speed * speed);
		out.heat_flux_w_m2 = heat_flux;
		out.plasma_intensity_01 = std::clamp((heat_flux - 25000.0f) / 450000.0f, 0.0f, 1.0f);
	}
}
