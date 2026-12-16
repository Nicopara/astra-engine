// Digital Molecular Matter (DMM) constitutive models for MLS-MPM.
// Expects sym_eigen(mat3 A, out mat3 V, out vec3 d) from mpm_fluid_inc.glsl.
// All stress helpers return the 3x3 Kirchhoff stress tensor tau = J * sigma
// and update F (plus state channels such as damage / plastic strain) in-place.

// Proper signed 3x3 SVD: F = U * diag(sig) * transpose(V) with det(U) = det(V) = +1.
// Eigenpairs are sorted descending so index 2 holds the smallest singular value,
// and degenerate singular columns are reconstructed via cross-product orthonormality.
void svd3_signed(mat3 F, out mat3 U, out vec3 sig, out mat3 V) {
	mat3 S = transpose(F) * F;
	vec3 d;
	sym_eigen(S, V, d);

	// Sort eigenvalues/vectors descending so sig.x >= sig.y >= sig.z in magnitude.
	if (d.x < d.y) {
		float td = d.x;
		d.x = d.y;
		d.y = td;
		vec3 tv = V[0];
		V[0] = V[1];
		V[1] = tv;
	}
	if (d.y < d.z) {
		float td = d.y;
		d.y = d.z;
		d.z = td;
		vec3 tv = V[1];
		V[1] = V[2];
		V[2] = tv;
	}
	if (d.x < d.y) {
		float td = d.x;
		d.x = d.y;
		d.y = td;
		vec3 tv = V[0];
		V[0] = V[1];
		V[1] = tv;
	}

	if (determinant(V) < 0.0) {
		V[2] = -V[2];
	}

	sig = sqrt(max(d, vec3(0.0)));
	mat3 B = F * V;

	if (sig.x < 1e-6) {
		U = mat3(1.0);
	} else {
		U[0] = B[0] / sig.x;
		float l0 = length(U[0]);
		U[0] = (l0 > 1e-6) ? (U[0] / l0) : vec3(1.0, 0.0, 0.0);

		if (sig.y < 1e-6) {
			vec3 ref = (abs(U[0].x) < 0.9) ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
			U[1] = normalize(cross(U[0], ref));
		} else {
			vec3 u1 = B[1] / sig.y;
			u1 -= dot(u1, U[0]) * U[0];
			float l1 = length(u1);
			if (l1 > 1e-5) {
				U[1] = u1 / l1;
			} else {
				vec3 ref = (abs(U[0].x) < 0.9) ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
				U[1] = normalize(cross(U[0], ref));
			}
		}
		U[2] = cross(U[0], U[1]);
	}

	if (determinant(F) < 0.0) {
		sig.z = -sig.z;
	}
}

// Polar rotation R = U * transpose(V) in SO(3) from deformation gradient F.
mat3 dmm_polar_rotation(mat3 F) {
	mat3 U, V;
	vec3 sig;
	svd3_signed(F, U, sig, V);
	return U * transpose(V);
}

// Elastic Rubber: Fixed Corotated hyperelasticity (zero inverse(F) singularity).
// tau = 2 * mu * (F - R) * F^T + lambda * (J - 1) * J * I.
mat3 dmm_stress_elastic(inout mat3 F, float mu, float lam, out float out_J) {
	mat3 U, V;
	vec3 sig;
	svd3_signed(F, U, sig, V);
	sig = clamp(sig, vec3(0.2), vec3(3.0));
	F = U * mat3(sig.x, 0, 0, 0, sig.y, 0, 0, 0, sig.z) * transpose(V);
	mat3 R = U * transpose(V);
	out_J = sig.x * sig.y * sig.z;
	return 2.0 * mu * (F - R) * transpose(F) + mat3(lam * (out_J - 1.0) * out_J);
}

// Ductile Metal: Hencky strain + von Mises (J2) radial return with linear isotropic hardening.
mat3 dmm_stress_metal(inout mat3 F, inout float alpha_p, float jitter, float mu, float lam, float yield_pa, float hard_pa, out float out_J) {
	mat3 U, V;
	vec3 sig;
	svd3_signed(F, U, sig, V);
	sig = clamp(sig, vec3(0.1), vec3(4.0));

	vec3 eps = log(sig);
	float tr = eps.x + eps.y + eps.z;
	vec3 eps_dev = eps - vec3(tr / 3.0);
	vec3 s_trial = 2.0 * mu * eps_dev;
	float svm = sqrt(1.5) * length(s_trial);
	float sy = max(1.0, (yield_pa + hard_pa * alpha_p) * jitter);

	if (svm > sy) {
		float dgamma = (svm - sy) / max(3.0 * mu + hard_pa, 1e-4);
		alpha_p = min(alpha_p + dgamma, 20.0);
		float shrink = max(0.0, 1.0 - (3.0 * mu * dgamma) / max(svm, 1e-6));
		eps_dev *= shrink;
		eps = eps_dev + vec3(tr / 3.0);
		sig = clamp(exp(eps), vec3(0.1), vec3(4.0));
	}

	F = U * mat3(sig.x, 0, 0, 0, sig.y, 0, 0, 0, sig.z) * transpose(V);
	out_J = sig.x * sig.y * sig.z;
	vec3 tau_p = 2.0 * mu * eps + vec3(lam * (eps.x + eps.y + eps.z));
	return U * mat3(tau_p.x, 0, 0, 0, tau_p.y, 0, 0, 0, tau_p.z) * transpose(U);
}

// Brittle Fracture (Glass / Concrete): Rankine maximum principal tensile stress
// criterion with tension/compression damage split and open-crack stretch release.
mat3 dmm_stress_brittle(inout mat3 F, inout float damage, inout float tag, float jitter, float mu, float lam, float frac_pa, float dmg_rate, float dmg_floor, out float out_J) {
	mat3 U, V;
	vec3 sig;
	svd3_signed(F, U, sig, V);
	sig = clamp(sig, vec3(0.15), vec3(3.0));
	float J = sig.x * sig.y * sig.z;

	vec3 tau_p = 2.0 * mu * (sig - vec3(1.0)) * sig + vec3(lam * (J - 1.0) * J);
	vec3 s_p = tau_p / max(J, 0.2);
	float s_max = max(0.0, max(s_p.x, max(s_p.y, s_p.z)));
	float sf = max(1.0, frac_pa * jitter);

	if (s_max > sf) {
		float xi = (s_max - sf) / sf;
		float dd = dmg_rate * xi * (1.0 - damage) + 0.08 * xi;
		damage = clamp(damage + dd, 0.0, 1.0);
	}
	if (damage >= 0.95) {
		tag = 1.0;
	}

	float g = (1.0 - damage) * (1.0 - damage);
	float g_tens = (damage >= 0.99) ? 0.0 : max(g, dmg_floor * (1.0 - damage));
	float g_comp = mix(0.30, 1.0, g);
	vec3 tau_eff = max(tau_p, vec3(0.0)) * g_tens + min(tau_p, vec3(0.0)) * g_comp;

	vec3 sig_rel = mix(sig, min(sig, vec3(1.0)), damage * damage);
	F = U * mat3(sig_rel.x, 0, 0, 0, sig_rel.y, 0, 0, 0, sig_rel.z) * transpose(V);
	out_J = sig_rel.x * sig_rel.y * sig_rel.z;

	return U * mat3(tau_eff.x, 0, 0, 0, tau_eff.y, 0, 0, 0, tau_eff.z) * transpose(U);
}

// Anisotropic Wood: Transversely isotropic Fixed Corotated matrix + longitudinal
// fiber stiffness along deformed grain vector a = F * a0, with separate cross-grain
// matrix splitting (d_perp) and fiber snapping (d_par).
mat3 dmm_stress_wood(inout mat3 F, inout float d_perp, inout float d_par, inout float tag, float jitter, float mu, float lam, vec3 a0_in, float e_fiber, float frac_pa, float cross_ratio, float dmg_rate, float dmg_floor, out float out_J) {
	mat3 U, V;
	vec3 sig;
	svd3_signed(F, U, sig, V);
	sig = clamp(sig, vec3(0.15), vec3(3.0));
	F = U * mat3(sig.x, 0, 0, 0, sig.y, 0, 0, 0, sig.z) * transpose(V);
	float J = sig.x * sig.y * sig.z;

	vec3 tau_p = 2.0 * mu * (sig - vec3(1.0)) * sig + vec3(lam * (J - 1.0) * J);
	mat3 tau_iso = U * mat3(tau_p.x, 0, 0, 0, tau_p.y, 0, 0, 0, tau_p.z) * transpose(U);

	vec3 a0 = (length(a0_in) > 1e-4) ? normalize(a0_in) : vec3(1.0, 0.0, 0.0);
	vec3 a = F * a0;
	float lam_f = max(length(a), 1e-4);
	vec3 a_hat = a / lam_f;
	mat3 A_outer = outerProduct(a_hat, a_hat);
	float fib_mag = e_fiber * (lam_f - 1.0) * lam_f;
	mat3 tau_fib = fib_mag * A_outer;

	mat3 sig_tot = (tau_iso + tau_fib) / max(J, 0.2);
	vec3 t_a = sig_tot * a_hat;
	float a_proj = dot(a_hat, t_a);
	float s_par = max(0.0, a_proj);
	float s_shear = length(t_a - a_proj * a_hat);

	vec3 ref = (abs(a_hat.x) < 0.9) ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
	vec3 b1 = normalize(cross(a_hat, ref));
	vec3 b2 = cross(a_hat, b1);
	float p11 = dot(b1, sig_tot * b1);
	float p22 = dot(b2, sig_tot * b2);
	float p12 = dot(b1, sig_tot * b2);
	float disc = sqrt(0.25 * (p11 - p22) * (p11 - p22) + p12 * p12);
	float s_cross = max(0.0, 0.5 * (p11 + p22) + disc);
	float s_perp = sqrt(s_cross * s_cross + s_shear * s_shear);

	float sf_par = max(1.0, frac_pa * jitter);
	float sf_perp = max(1.0, sf_par * clamp(cross_ratio, 0.05, 1.0));

	if (s_perp > sf_perp) {
		float xi = (s_perp - sf_perp) / sf_perp;
		float dd = dmg_rate * xi * (1.0 - d_perp) + 0.08 * xi;
		d_perp = clamp(d_perp + dd, 0.0, 1.0);
	}
	if (s_par > sf_par) {
		float xi = (s_par - sf_par) / sf_par;
		float dd = dmg_rate * xi * (1.0 - d_par) + 0.08 * xi;
		d_par = clamp(d_par + dd, 0.0, 1.0);
	}
	if (d_perp >= 0.95 || d_par >= 0.95) {
		tag = 1.0;
	}

	float gp = (1.0 - d_perp) * (1.0 - d_perp);
	float g_perp = (d_perp >= 0.99) ? 0.0 : max(gp, dmg_floor * (1.0 - d_perp));
	float g_perp_comp = mix(0.30, 1.0, gp);
	vec3 tau_p_eff = max(tau_p, vec3(0.0)) * g_perp + min(tau_p, vec3(0.0)) * g_perp_comp;
	mat3 tau_iso_eff = U * mat3(tau_p_eff.x, 0, 0, 0, tau_p_eff.y, 0, 0, 0, tau_p_eff.z) * transpose(U);

	float gf = (1.0 - d_par) * (1.0 - d_par);
	float fib_scale = (lam_f >= 1.0)
			? ((d_par >= 0.99) ? 0.0 : gf)
			: mix(0.30, 1.0, gf);
	mat3 tau_fib_eff = (fib_mag * fib_scale) * A_outer;

	float d_rel = max(d_perp * 0.85, d_par);
	vec3 sig_rel = mix(sig, min(sig, vec3(1.0)), d_rel * d_rel);
	F = U * mat3(sig_rel.x, 0, 0, 0, sig_rel.y, 0, 0, 0, sig_rel.z) * transpose(V);
	out_J = sig_rel.x * sig_rel.y * sig_rel.z;

	return tau_iso_eff + tau_fib_eff;
}
