cmake_minimum_required(VERSION 3.21)
project(wasm_image_decoder LANGUAGES C CXX)

include(cmake/ReproducibleBuild.cmake)

option(WASM_IMG_BUILD_TESTS "Build decoder validation tests" ${PROJECT_IS_TOP_LEVEL})
option(WASM_IMG_BUILD_BENCH "Build decoder microbenchmark" ${PROJECT_IS_TOP_LEVEL})
option(WASM_IMG_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(WASM_IMG_ENABLE_TSAN "Enable ThreadSanitizer" OFF)

if(WASM_IMG_ENABLE_SANITIZERS AND WASM_IMG_ENABLE_TSAN)
    message(FATAL_ERROR "Use separate build trees for ASan and TSan")
endif()
if(WASM_IMG_ENABLE_SANITIZERS OR WASM_IMG_ENABLE_TSAN)
    if(MSVC OR NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "Sanitizers require GCC or Clang")
    endif()
    if(WASM_IMG_ENABLE_TSAN)
        set(_wasm_img_sanitize -fsanitize=thread)
    else()
        set(_wasm_img_sanitize -fsanitize=address,undefined)
    endif()
    add_compile_options(${_wasm_img_sanitize} -fno-omit-frame-pointer -fno-sanitize-recover=all)
endif()

find_package(Threads REQUIRED)
add_library(wasm_image_decoder_rt STATIC
    wasm-rt/wasm-rt-impl.c
    wasm-rt/wasm-rt-mem-impl.c
    wasm-rt/wasm-rt-exceptions-impl.c
    generated/driscord_img_decoder.c
)
add_library(driscord_wasm_image_decoder_rt ALIAS wasm_image_decoder_rt)
add_library(wasm_image_decoder::rt ALIAS wasm_image_decoder_rt)
set_target_properties(wasm_image_decoder_rt PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON UNITY_BUILD OFF)
target_include_directories(wasm_image_decoder_rt PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/wasm-rt>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/generated>")
target_compile_definitions(wasm_image_decoder_rt PUBLIC
    WASM_RT_USE_MMAP=0
    WASM_RT_MEMCHECK_BOUNDS_CHECK=1
    WASM_RT_STACK_DEPTH_COUNT=1)
target_link_libraries(wasm_image_decoder_rt PRIVATE Threads::Threads)
if(UNIX)
    target_link_libraries(wasm_image_decoder_rt PRIVATE m)
endif()
if(NOT MSVC AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # wasm2c emits wrapping arithmetic. Also handle UBSan inherited from a parent.
    set_source_files_properties(generated/driscord_img_decoder.c PROPERTIES
        COMPILE_OPTIONS "-fno-sanitize=undefined")
endif()
if(_wasm_img_sanitize)
    target_link_options(wasm_image_decoder_rt INTERFACE ${_wasm_img_sanitize})
endif()
if(WASM_IMG_ENABLE_TSAN)
    # glibc 2.41+ sigsetjmp/siglongjmp triggers an internal TSan interceptor abort;
    # route wasm_rt_trap through a C++ exception unwind across the C runtime under TSan.
    target_compile_options(wasm_image_decoder_rt PRIVATE -fexceptions)
    target_compile_definitions(wasm_image_decoder_rt PUBLIC WASM_RT_TRAP_HANDLER=wasm_img_trap_throw)
endif()

add_library(wasm_image_decoder STATIC src/decoder.cpp)
add_library(wasm_image_decoder::wasm_image_decoder ALIAS wasm_image_decoder)
target_compile_features(wasm_image_decoder PUBLIC cxx_std_23)
set_target_properties(wasm_image_decoder PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(wasm_image_decoder PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(wasm_image_decoder PRIVATE wasm_image_decoder::rt)

if(WASM_IMG_BUILD_TESTS OR WASM_IMG_BUILD_BENCH)
    function(wasm_img_executable name)
        add_executable(${name} tests/${name}.cpp)
        target_link_libraries(${name} PRIVATE wasm_image_decoder::wasm_image_decoder)
        target_compile_definitions(${name} PRIVATE WASM_IMG_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/")
    endfunction()
endif()

if(WASM_IMG_BUILD_TESTS)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME check_zero_imports COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_zero_imports.py"
        "$<TARGET_PROPERTY:wasm_image_decoder_rt,COMPILE_DEFINITIONS>")
    set(_wasm_img_tests test_decoder_formats test_fuzz_bombs test_threads)
    if(UNIX)
        list(APPEND _wasm_img_tests test_guard_pages)
    endif()
    foreach(name IN LISTS _wasm_img_tests)
        wasm_img_executable(${name})
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endforeach()
    foreach(name IN ITEMS test_fuzz_bombs test_threads)
        target_include_directories(${name} PRIVATE src)
        target_link_libraries(${name} PRIVATE wasm_image_decoder::rt)
    endforeach()
    target_link_libraries(test_threads PRIVATE Threads::Threads)
    if(WASM_IMG_ENABLE_SANITIZERS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set_tests_properties(test_fuzz_bombs PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1")
    endif()
endif()

if(WASM_IMG_BUILD_BENCH)
    wasm_img_executable(bench_decoder)
endif()
