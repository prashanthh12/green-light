#include "register_types.h"
#include "greenlight_career.h"
#include "greenlight_engine.h"

#include <godot_cpp/godot.hpp>

using namespace godot;

void initialize_greenlight_module(
    ModuleInitializationLevel p_level)
{
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
    {
        return;
    }

    GDREGISTER_CLASS(GreenlightEngine);
    GDREGISTER_CLASS(GreenlightCareer);
}

void uninitialize_greenlight_module(
    ModuleInitializationLevel p_level)
{
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE)
    {
        return;
    }
}

extern "C"
{
    GDExtensionBool GDE_EXPORT greenlight_library_init(
        GDExtensionInterfaceGetProcAddress p_get_proc_address,
        GDExtensionClassLibraryPtr p_library,
        GDExtensionInitialization *r_initialization)
    {
        GDExtensionBinding::InitObject init_obj(
            p_get_proc_address,
            p_library,
            r_initialization
        );

        init_obj.register_initializer(
            initialize_greenlight_module
        );

        init_obj.register_terminator(
            uninitialize_greenlight_module
        );

        init_obj.set_minimum_library_initialization_level(
            MODULE_INITIALIZATION_LEVEL_SCENE
        );

        return init_obj.init();
    }
}