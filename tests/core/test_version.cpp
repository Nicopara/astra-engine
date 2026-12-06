/**************************************************************************/
/*  test_version.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            AD ASTRA ENGINE                             */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_version)

#include "core/config/engine.h"
#include "core/version.h"

namespace TestVersion {

TEST_CASE("[Version] Date parsing and Valve-style epoch build numbers") {
	int y = 0, m = 0, d = 0;

	CHECK(astra_parse_date_ymd("2026-12-06", y, m, d));
	CHECK(y == 2026);
	CHECK(m == 12);
	CHECK(d == 6);

	CHECK(astra_parse_date_ymd("Dec  6 2026", y, m, d));
	CHECK(y == 2026);
	CHECK(m == 12);
	CHECK(d == 6);

	CHECK(astra_parse_date_ymd("Feb 29 2028", y, m, d));
	CHECK(y == 2028);
	CHECK(m == 2);
	CHECK(d == 29);

	CHECK_FALSE(astra_parse_date_ymd("", y, m, d));
	CHECK_FALSE(astra_parse_date_ymd("invalid", y, m, d));

	CHECK(astra_compute_build_number("2026-12-06", "2026-12-06") == 0);
	CHECK(astra_compute_build_number("Dec  6 2026", "2026-12-06") == 0);
	CHECK(astra_compute_build_number("2026-12-07", "2026-12-06") == 1);
	CHECK(astra_compute_build_number("2027-12-06", "2026-12-06") == 365);
	// 2028 is a leap year: 2027-12-06 (365) + 25 (Dec) + 31 (Jan) + 29 (Feb) + 1 (Mar 1) = 451.
	CHECK(astra_compute_build_number("2028-02-29", "2026-12-06") == 450);
	CHECK(astra_compute_build_number("2028-03-01", "2026-12-06") == 451);

	CHECK(astra_get_build_number() >= 0);
}

TEST_CASE("[Version] Game version.inf parsing and fallbacks") {
	const String sample_inf =
			"# Comment line\n"
			"PatchVersion=42\n"
			"ClientVersion=42\n"
			"ServerVersion=42\n"
			"EngineBuild=10\n"
			"EpochDate=2026-12-06\n"
			"BuildDate=2026-12-16\n";

	Dictionary info = Engine::parse_version_inf_text(sample_inf, 0, "0.1.0");
	CHECK(String(info["patch_version"]) == "42");
	CHECK(String(info["client_version"]) == "42");
	CHECK(String(info["server_version"]) == "42");
	CHECK(int(info["engine_build"]) == 10);
	CHECK(int(info["build_number"]) == 10);
	CHECK(String(info["epoch"]) == "2026-12-06");
	CHECK(String(info["source"]) == "version.inf");

	// Empty manifest falls back to ProjectSettings-style version and default engine build.
	Dictionary fallback = Engine::parse_version_inf_text("", 5, "1.2.3");
	CHECK(String(fallback["patch_version"]) == "1.2.3");
	CHECK(String(fallback["client_version"]) == "1.2.3");
	CHECK(String(fallback["server_version"]) == "1.2.3");
	CHECK(int(fallback["engine_build"]) == 5);
	CHECK(String(fallback["source"]) == "project_settings");
}

} // namespace TestVersion
