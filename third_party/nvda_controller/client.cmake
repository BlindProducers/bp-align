set(sdk_version "${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}")
if(NOT sdk_version)
    string(REGEX REPLACE "[\\/]$" "" sdk_version "$ENV{WindowsSDKVersion}")
endif()
set(program_files_x86 "ProgramFiles(x86)")
find_program(MIDL midl REQUIRED HINTS
    "$ENV{WindowsSdkDir}/bin/${sdk_version}/x64"
    "$ENV{${program_files_x86}}/Windows Kits/10/bin/${sdk_version}/x64")

get_filename_component(cl_dir "${CMAKE_C_COMPILER}" DIRECTORY)
set(stub_dir "${CMAKE_CURRENT_BINARY_DIR}/nvda_controller")
file(MAKE_DIRECTORY "${stub_dir}")
add_custom_command(
    OUTPUT "${stub_dir}/nvdaController.h" "${stub_dir}/nvdaController_c.c"
    COMMAND "${CMAKE_COMMAND}" "-DMIDL=${MIDL}" "-DCL_DIR=${cl_dir}" -DMIDL_ENV=x64
        "-DSOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}" "-DOUTPUT_DIR=${stub_dir}"
        -P "${CMAKE_CURRENT_LIST_DIR}/generate_stub.cmake"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/nvdaController.idl" "${CMAKE_CURRENT_LIST_DIR}/nvdaController.acf"
            "${CMAKE_CURRENT_LIST_DIR}/generate_stub.cmake"
    VERBATIM)
add_library(nvda_client STATIC "${stub_dir}/nvdaController_c.c")
target_include_directories(nvda_client PUBLIC "${stub_dir}")
target_link_libraries(nvda_client PUBLIC rpcrt4)
