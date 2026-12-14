#include "astra_ballistics_step_result.h"

#include "core/object/class_db.h"

void AstraBallisticsStepResult::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_impact_count"), &AstraBallisticsStepResult::get_impact_count);
	ClassDB::bind_method(D_METHOD("get_projectile_indices"), &AstraBallisticsStepResult::get_projectile_indices);
	ClassDB::bind_method(D_METHOD("get_positions"), &AstraBallisticsStepResult::get_positions);
	ClassDB::bind_method(D_METHOD("get_normals"), &AstraBallisticsStepResult::get_normals);
	ClassDB::bind_method(D_METHOD("get_impact_speeds"), &AstraBallisticsStepResult::get_impact_speeds);
	ClassDB::bind_method(D_METHOD("get_user_data"), &AstraBallisticsStepResult::get_user_data);
}
