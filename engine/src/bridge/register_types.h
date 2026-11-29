#ifndef GREENLIGHT_REGISTER_TYPES_H
#define GREENLIGHT_REGISTER_TYPES_H

#include <godot_cpp/core/class_db.hpp>

void initialize_greenlight_module(
    godot::ModuleInitializationLevel p_level
);

void uninitialize_greenlight_module(
    godot::ModuleInitializationLevel p_level
);

#endif