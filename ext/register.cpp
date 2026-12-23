#include "space_sim.h"
#include <gdextension_interface.h>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;
static void init_ext(ModuleInitializationLevel l) {
    if (l == MODULE_INITIALIZATION_LEVEL_SCENE) GDREGISTER_CLASS(SpaceSim);
}
static void done_ext(ModuleInitializationLevel) {}
extern "C" GDExtensionBool GDE_EXPORT spacesim_init(GDExtensionInterfaceGetProcAddress p, GDExtensionClassLibraryPtr lib,
                                                    GDExtensionInitialization* r) {
    GDExtensionBinding::InitObject o(p, lib, r);
    o.register_initializer(init_ext);
    o.register_terminator(done_ext);
    o.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
    return o.init();
}
