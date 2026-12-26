include(FetchContent)
FetchContent_Declare(opendsp
    GIT_REPOSITORY https://github.com/Cellenseres/OpenDSP.git
    GIT_TAG 7302b7a75719ccf7ef915547a0d2a41a9becc17b)
FetchContent_MakeAvailable(opendsp)


# Older homebrew loaders expose the standard NDSP banks, not every DSP bank.
# Verify access to the optional extension mailbox before dereferencing it.
# Apply the small compatibility patch to the pinned upstream source once;
# reconfiguration and shared source caches must be safe to reuse.
find_package(Git REQUIRED)
set(mailbox_patch "${CMAKE_CURRENT_LIST_DIR}/OpenDSPMailboxGuard.patch")
execute_process(
    COMMAND "${GIT_EXECUTABLE}" apply --check "${mailbox_patch}"
    WORKING_DIRECTORY "${opendsp_SOURCE_DIR}"
    RESULT_VARIABLE mailbox_patch_check
    OUTPUT_QUIET ERROR_QUIET)
if(mailbox_patch_check EQUAL 0)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply "${mailbox_patch}"
        WORKING_DIRECTORY "${opendsp_SOURCE_DIR}"
        COMMAND_ERROR_IS_FATAL ANY)
else()
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${mailbox_patch}"
        WORKING_DIRECTORY "${opendsp_SOURCE_DIR}"
        RESULT_VARIABLE mailbox_patch_applied
        OUTPUT_QUIET ERROR_QUIET)
    if(NOT mailbox_patch_applied EQUAL 0)
        message(FATAL_ERROR "OpenDSP mailbox compatibility patch no longer matches the pinned source.")
    endif()
endif()

# The games stream their own ADPCM and PCM. Use the upstream unbanked firmware.
set(firmware "${opendsp_SOURCE_DIR}/firmware")
set(library "${opendsp_SOURCE_DIR}/library")
set(dsp_objects "")
foreach(unit opendsp ndsp_bounded embedded mailbox codec_events effects
             aac_api aac_dsp mp3_api mp3_arm11 aac/decoder aac/syntax
             aac/spectrum aac/filterbank aac/tables)
    list(APPEND dsp_objects "${library}/source/${unit}.c")
endforeach()
set(image "${CMAKE_CURRENT_BINARY_DIR}/opendsp-firmware.o")
add_custom_command(OUTPUT "${image}"
    COMMAND "${CMAKE_C_COMPILER}" -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
            -x assembler-with-cpp -c "${library}/source/firmware.s" -o "${image}"
    WORKING_DIRECTORY "${firmware}"
    DEPENDS "${library}/source/firmware.s" "${firmware}/opendsp.cdc"
            "${firmware}/aac_tables.bin" "${firmware}/mp3_tables.bin" VERBATIM)
add_library(touhou_opendsp STATIC ${dsp_objects} "${image}")
target_include_directories(touhou_opendsp PUBLIC "${library}/include" PRIVATE "${firmware}")
target_compile_options(touhou_opendsp PRIVATE -ffunction-sections -fdata-sections -fno-strict-aliasing)
target_link_libraries(touhou_opendsp PUBLIC ctru m)
