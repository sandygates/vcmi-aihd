cmake_minimum_required(VERSION 3.20)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	project(VCMIHighResGen VERSION 1.0.0 LANGUAGES CXX)
	set(HIGHRES_STANDALONE ON)
else()
	set(HIGHRES_STANDALONE OFF)
endif()

if(NOT WIN32)
	message(FATAL_ERROR "The standalone high-resolution generator is currently supported on Windows only")
endif()

set(HIGH_RES_GENERATOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(HIGH_RES_GENERATOR_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}")
set(HIGH_RES_GENERATOR_CORE_DIR "${HIGH_RES_GENERATOR_DIR}/core")
set(HIGH_RES_GENERATOR_GUI_DIR "${HIGH_RES_GENERATOR_DIR}/gui")
set(HIGH_RES_GENERATOR_RUNTIME_DIR "${HIGH_RES_GENERATOR_DIR}/runtime")

option(HIGHRES_BUILD_TESTS "Build highresgen unit tests" ${ENABLE_TEST})

if(HIGHRES_STANDALONE)
	set(CMAKE_CXX_STANDARD 20)
	set(CMAKE_CXX_STANDARD_REQUIRED ON)
	set(CMAKE_CXX_EXTENSIONS OFF)

	set(VCMI_SOURCE_DIR "" CACHE PATH "Path to VCMI source tree for ENABLE_MINIMAL_LIB build")
	set(VCMI_GIT_REPOSITORY "" CACHE STRING "Optional Git URL to fetch VCMI when VCMI_SOURCE_DIR is not provided")
	set(VCMI_GIT_TAG "develop" CACHE STRING "Git tag/branch/commit for FetchContent VCMI")

	if(NOT VCMI_SOURCE_DIR)
		get_filename_component(_sibling_vcmi "${CMAKE_CURRENT_SOURCE_DIR}/../vcmi" ABSOLUTE)
		if(EXISTS "${_sibling_vcmi}/CMakeLists.txt")
			set(VCMI_SOURCE_DIR "${_sibling_vcmi}" CACHE PATH "Path to VCMI source tree for ENABLE_MINIMAL_LIB build" FORCE)
		endif()
	endif()

	if(NOT VCMI_SOURCE_DIR AND VCMI_GIT_REPOSITORY)
		include(FetchContent)
		FetchContent_Declare(
			vcmi_minimal_source
			GIT_REPOSITORY "${VCMI_GIT_REPOSITORY}"
			GIT_TAG "${VCMI_GIT_TAG}"
			GIT_SHALLOW TRUE
		)
		FetchContent_Populate(vcmi_minimal_source)
		set(VCMI_SOURCE_DIR "${vcmi_minimal_source_SOURCE_DIR}")
	endif()

	if(NOT VCMI_SOURCE_DIR OR NOT EXISTS "${VCMI_SOURCE_DIR}/CMakeLists.txt")
		message(FATAL_ERROR
			"Standalone vcmi-highresgen build requires VCMI minimal library sources.\n"
			"Pass -DVCMI_SOURCE_DIR=<path/to/vcmi> (or place vcmi at ../vcmi), "
			"or set -DVCMI_GIT_REPOSITORY=<url> [-DVCMI_GIT_TAG=<ref>]."
		)
	endif()

	set(VCMI_ROOT_DIR "${VCMI_SOURCE_DIR}")

	# Configure VCMI as a minimal subproject: only VFS/LOD/ZIP, JSON, logging, VCMIDirs, and vcmiqt.
	set(ENABLE_MINIMAL_LIB ON CACHE BOOL "" FORCE)
	set(ENABLE_VCMIQT ON CACHE BOOL "" FORCE)
	set(ENABLE_CLIENT OFF CACHE BOOL "" FORCE)
	set(ENABLE_SERVER OFF CACHE BOOL "" FORCE)
	set(ENABLE_LAUNCHER OFF CACHE BOOL "" FORCE)
	set(ENABLE_EDITOR OFF CACHE BOOL "" FORCE)
	set(ENABLE_TEST OFF CACHE BOOL "" FORCE)
	set(ENABLE_LOBBY OFF CACHE BOOL "" FORCE)
	set(ENABLE_DISCORD OFF CACHE BOOL "" FORCE)
	set(ENABLE_VIDEO OFF CACHE BOOL "" FORCE)
	set(COPY_CONFIG_ON_BUILD OFF CACHE BOOL "" FORCE)
	set(ENABLE_HIGH_RES_GENERATOR OFF CACHE BOOL "" FORCE)

	add_subdirectory("${VCMI_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/vcmi-minimal")

	if(NOT DEFINED BIN_DIR)
		set(BIN_DIR ".")
	endif()
	if(NOT DEFINED DATA_DIR)
		set(DATA_DIR ".")
	endif()
else()
	set(VCMI_ROOT_DIR "${CMAKE_SOURCE_DIR}")
endif()

find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Network)

set(CMAKE_POLICY_VERSION_MINIMUM "3.5" CACHE STRING "" FORCE)

# Runtime helpers are defined before targets that attach their post-build packaging.
add_subdirectory(dependencies)
add_library(highres_xbrz STATIC
	"${HIGH_RES_GENERATOR_DIR}/third-party/xBRZ/xbrz.cpp"
)
target_include_directories(highres_xbrz
	PUBLIC
		"${HIGH_RES_GENERATOR_DIR}/third-party/xBRZ"
)
add_subdirectory(core)
add_subdirectory(runtime)

set(HIGHRES_REALESRGAN_BUILD_EXECUTABLES ON CACHE BOOL "" FORCE)
set(HIGHRES_REALESRGAN_BUILD_TESTS ${HIGHRES_BUILD_TESTS} CACHE BOOL "" FORCE)
add_subdirectory(realesrgan_mvp)
if(COMMAND vcmi_set_output_dir)
	vcmi_set_output_dir(highres_realesrgan_core "")
	if(TARGET highres_realesrgan_core_tests)
		vcmi_set_output_dir(highres_realesrgan_core_tests "")
	endif()
endif()

add_subdirectory(gui)

if(HIGHRES_BUILD_TESTS)
	enable_testing()
	add_subdirectory(tests)
endif()

highresgen_install_runtime()

if(HIGHRES_STANDALONE)
	include("${HIGH_RES_GENERATOR_DIR}/cmake/HighResPackaging.cmake")
endif()
