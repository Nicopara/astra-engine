/**************************************************************************/
/*  version.cpp                                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                            AD ASTRA ENGINE                             */
/*                        https://godotengine.org                         */
/**************************************************************************/

#include "core/version.h"

#include <cstring>

namespace {

// Howard Hinnant's civil-from-days / days-from-civil algorithm (days since 1970-01-01).
constexpr int days_from_civil(int y, int m, int d) {
	y -= m <= 2;
	const int era = (y >= 0 ? y : y - 399) / 400;
	const int yoe = y - era * 400;
	const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

int parse_month_abbrev(const char *p_str) {
	static const char *const MONTHS[12] = {
		"Jan", "Feb", "Mar", "Apr", "May", "Jun",
		"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
	};
	for (int i = 0; i < 12; i++) {
		if (std::strncmp(p_str, MONTHS[i], 3) == 0) {
			return i + 1;
		}
	}
	return 0;
}

bool parse_int_digits(const char *p_str, int p_len, int &r_val) {
	int val = 0;
	for (int i = 0; i < p_len; i++) {
		char c = p_str[i];
		if (c < '0' || c > '9') {
			return false;
		}
		val = val * 10 + (c - '0');
	}
	r_val = val;
	return true;
}

} // namespace

bool astra_parse_date_ymd(const char *p_date_str, int &r_year, int &r_month, int &r_day) {
	if (!p_date_str) {
		return false;
	}
	const size_t len = std::strlen(p_date_str);

	// ISO 8601: "YYYY-MM-DD" (length 10)
	if (len >= 10 && p_date_str[4] == '-' && p_date_str[7] == '-') {
		int y = 0, m = 0, d = 0;
		if (!parse_int_digits(p_date_str, 4, y) ||
				!parse_int_digits(p_date_str + 5, 2, m) ||
				!parse_int_digits(p_date_str + 8, 2, d)) {
			return false;
		}
		if (m < 1 || m > 12 || d < 1 || d > 31) {
			return false;
		}
		r_year = y;
		r_month = m;
		r_day = d;
		return true;
	}

	// C/C++ __DATE__ format: "Mmm dd yyyy" (e.g., "Dec  6 2026" or "Dec 16 2026", length 11)
	if (len == 11 && p_date_str[3] == ' ' && p_date_str[6] == ' ') {
		const int m = parse_month_abbrev(p_date_str);
		if (m == 0) {
			return false;
		}
		int d = 0;
		if (p_date_str[4] == ' ') {
			if (!parse_int_digits(p_date_str + 5, 1, d)) {
				return false;
			}
		} else {
			if (!parse_int_digits(p_date_str + 4, 2, d)) {
				return false;
			}
		}
		int y = 0;
		if (!parse_int_digits(p_date_str + 7, 4, y)) {
			return false;
		}
		if (d < 1 || d > 31) {
			return false;
		}
		r_year = y;
		r_month = m;
		r_day = d;
		return true;
	}

	return false;
}

int astra_compute_build_number(const char *p_date_str, const char *p_epoch_str) {
	int y = 0, m = 0, d = 0;
	int ey = 0, em = 0, ed = 0;
	if (!astra_parse_date_ymd(p_date_str, y, m, d)) {
		return -1;
	}
	if (!astra_parse_date_ymd(p_epoch_str ? p_epoch_str : ASTRA_VERSION_EPOCH, ey, em, ed)) {
		return -1;
	}
	return days_from_civil(y, m, d) - days_from_civil(ey, em, ed);
}

int astra_get_build_number() {
	static const int build_num = astra_compute_build_number(__DATE__, ASTRA_VERSION_EPOCH);
	return build_num;
}

const char *astra_get_build_date() {
	return __DATE__;
}

const char *astra_get_build_time() {
	return __TIME__;
}
