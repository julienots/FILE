cmake_minimum_required(VERSION 3.24)
# Optional end-to-end import using Blender's default cube, including a name collision.
string(RANDOM LENGTH 12 suffix)
set(work "${OUT}/${suffix}")
file(MAKE_DIRECTORY "${work}")
set(stem "${work}/Cube test")
execute_process(COMMAND "${BLENDER}" --background --factory-startup --disable-autoexec --python-exit-code 1
    --python-expr "import bpy,sys; bpy.ops.wm.save_as_mainfile(filepath=sys.argv[-1])" -- "${stem}.blend"
    COMMAND_ERROR_IS_FATAL ANY)
file(WRITE "${stem}.glb" "original")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "AGR_BLENDER=${BLENDER}" "${EDITOR}"
    --import-blend "${stem}.blend" --output "${work}" COMMAND_ERROR_IS_FATAL ANY)
file(READ "${stem}.glb" original)
file(READ "${stem}_2.glb" magic LIMIT 4 HEX)
if(NOT "${original}" STREQUAL "original" OR NOT "${magic}" STREQUAL "676c5446")
    message(FATAL_ERROR "Existing asset changed or missing GLB header")
endif()
file(REMOVE_RECURSE "${work}")
