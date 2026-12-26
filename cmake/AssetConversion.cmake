function(touhou_ctr_converter target game_id)
    set(converter "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/AssetConversion.cpp")
    set(manifest "${CMAKE_SOURCE_DIR}/updates.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    file(READ "${manifest}" metadata)
    foreach(key size sha256 classicOffset)
        string(JSON ${key} GET "${metadata}" converter ${key})
    endforeach()
    target_sources(${target} PRIVATE "${converter}")
    set_source_files_properties("${converter}" PROPERTIES
        COMPILE_DEFINITIONS "CONVERT_GAME=${game_id};RESOURCE_BYTES=${size};RESOURCE_HASH=\"${sha256}\";CLASSIC_OFFSET=${classicOffset}"
        COMPILE_OPTIONS "-fno-fast-math;-ffp-contract=off")
    target_link_libraries(${target} PRIVATE png jpeg z)
    if(game_id EQUAL 6)
        include(FetchContent)
        FetchContent_Declare(classic_zstd
            GIT_REPOSITORY https://github.com/facebook/zstd.git
            GIT_TAG f8745da6ff1ad1e7bab384bd1f9d742439278e99
            SOURCE_SUBDIR lib/decompress)
        FetchContent_Declare(classic_zng
            GIT_REPOSITORY https://github.com/zlib-ng/zlib-ng.git
            GIT_TAG 12731092979c6d07f42da27da673a9f6c7b13586)
        set(BUILD_TESTING OFF)
        set(BUILD_SHARED_LIBS OFF)
        set(ZLIB_COMPAT OFF)
        set(ZLIB_ALIASES OFF)
        set(WITH_GZFILEOP OFF)
        set(WITH_OPTIM OFF)
        FetchContent_MakeAvailable(classic_zstd classic_zng)
        file(GLOB decoder_sources "${classic_zstd_SOURCE_DIR}/lib/common/*.c"
                                  "${classic_zstd_SOURCE_DIR}/lib/decompress/*.c")
        add_library(classic_decoder STATIC ${decoder_sources})
        target_compile_definitions(classic_decoder PRIVATE ZSTD_DISABLE_ASM)
        target_include_directories(classic_decoder PUBLIC "${classic_zstd_SOURCE_DIR}/lib")
        add_library(classic_sheet STATIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/ClassicSheet.cpp")
        target_link_libraries(classic_sheet PRIVATE zlib-ng::zlibstatic)
        target_link_libraries(${target} PRIVATE classic_decoder classic_sheet)
    endif()
endfunction()
