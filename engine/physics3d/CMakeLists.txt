agr_add_module(physics3d
    SOURCES
        src/ConvexDecomposition.cpp
        src/Physics3DComponents.cpp
        src/Physics3DWorld.cpp
        src/Physics3DPlugin.cpp
    PUBLIC_DEPS
        agr::runtime
    PRIVATE_DEPS
        agr::assets
        Jolt)
target_include_directories(agr_physics3d SYSTEM PRIVATE "${vhacd_SOURCE_DIR}")
