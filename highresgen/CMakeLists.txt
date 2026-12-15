set(HIGH_RES_GENERATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(HIGH_RES_GENERATOR_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}")
set(HIGH_RES_GENERATOR_CORE_DIR "${HIGH_RES_GENERATOR_DIR}/core")
set(HIGH_RES_GENERATOR_GUI_DIR "${HIGH_RES_GENERATOR_DIR}/gui")
set(HIGH_RES_GENERATOR_WORKER_DIR "${HIGH_RES_GENERATOR_DIR}/worker")
set(HIGH_RES_GENERATOR_RUNTIME_DIR "${HIGH_RES_GENERATOR_DIR}/runtime")

if(NOT WIN32)
	message(FATAL_ERROR "The standalone high-resolution generator is currently supported on Windows only")
endif()

set(CMAKE_POLICY_VERSION_MINIMUM "3.5" CACHE STRING "" FORCE)

# Runtime helpers are defined before targets that attach their post-build packaging.
add_subdirectory(dependencies)
add_library(highres_xbrz STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../client/filters/xBRZ/xbrz.cpp"
)
target_include_directories(highres_xbrz
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/../client/filters/xBRZ"
)
add_subdirectory(core)
add_subdirectory(runtime)

set(HIGHRES_REALESRGAN_BUILD_EXECUTABLES ON CACHE BOOL "" FORCE)
set(HIGHRES_REALESRGAN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(realesrgan_mvp)
vcmi_set_output_dir(highres_realesrgan_core "")

add_subdirectory(worker)
add_subdirectory(gui)

highresgen_install_runtime()
