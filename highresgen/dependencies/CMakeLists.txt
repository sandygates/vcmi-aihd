# Keep generated ncnn version metadata aligned with the pinned release tag.
set(NCNN_RELEASE_VERSION "20261020")
set(NCNN_VERSION "${NCNN_RELEASE_VERSION}" CACHE STRING "ncnn release version" FORCE)
set(NCNN_VULKAN ON CACHE BOOL "" FORCE)
set(NCNN_BUILD_BENCHMARK OFF CACHE BOOL "" FORCE)
set(NCNN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NCNN_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(NCNN_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(NCNN_INSTALL_SDK OFF CACHE BOOL "" FORCE)
set(NCNN_SHARED_LIB OFF CACHE BOOL "" FORCE)
# Disable unused ncnn APIs, quantized/bf16 paths, and niche x86 SIMD variants to reduce compile time.
set(NCNN_C_API OFF CACHE BOOL "" FORCE)
set(NCNN_PIXEL_ROTATE OFF CACHE BOOL "" FORCE)
set(NCNN_PIXEL_AFFINE OFF CACHE BOOL "" FORCE)
set(NCNN_PIXEL_DRAWING OFF CACHE BOOL "" FORCE)
set(NCNN_INT8 OFF CACHE BOOL "" FORCE)
set(NCNN_WEIGHT_QUANT OFF CACHE BOOL "" FORCE)
set(NCNN_BF16 OFF CACHE BOOL "" FORCE)
set(NCNN_AVX512 OFF CACHE BOOL "" FORCE)
set(NCNN_AVX512VNNI OFF CACHE BOOL "" FORCE)
set(NCNN_AVX512BF16 OFF CACHE BOOL "" FORCE)
set(NCNN_AVX512FP16 OFF CACHE BOOL "" FORCE)
set(NCNN_AVXVNNI OFF CACHE BOOL "" FORCE)
set(NCNN_AVXVNNIINT8 OFF CACHE BOOL "" FORCE)
set(NCNN_AVXVNNIINT16 OFF CACHE BOOL "" FORCE)
set(NCNN_AVXNECONVERT OFF CACHE BOOL "" FORCE)
set(NCNN_XOP OFF CACHE BOOL "" FORCE)
set(NCNN_FMA4 OFF CACHE BOOL "" FORCE)
find_package(Vulkan REQUIRED)
add_subdirectory(
	"${HIGH_RES_GENERATOR_CORE_DIR}/ncnn"
	"${HIGH_RES_GENERATOR_BINARY_DIR}/ncnn"
)

# Face restoration prefers the official DirectML provider and falls back to CPU ONNX Runtime.
option(VCMI_USE_ONNXRUNTIME_DIRECTML
	"Use the official DirectML ONNX Runtime package for face restoration" ON)
option(VCMI_FETCH_ONNXRUNTIME_DIRECTML
	"Download official DirectML ONNX Runtime packages when no local runtime is configured" ON)
set(VCMI_ONNXRUNTIME_DIRECTML_ROOT "" CACHE PATH
	"Path containing include/, lib/, and bin/ from Microsoft.ML.OnnxRuntime.DirectML")

set(_directml_runtime_available OFF)
set(_directml_runtime_root "${VCMI_ONNXRUNTIME_DIRECTML_ROOT}")
if(VCMI_USE_ONNXRUNTIME_DIRECTML AND NOT _directml_runtime_root)
	set(_directml_runtime_root "${HIGH_RES_GENERATOR_BINARY_DIR}/onnxruntime-directml-runtime")
	set(_directml_marker "${_directml_runtime_root}/.ready")
	if(NOT EXISTS "${_directml_marker}" AND VCMI_FETCH_ONNXRUNTIME_DIRECTML)
		set(_directml_package_dir "${HIGH_RES_GENERATOR_BINARY_DIR}/onnxruntime-directml-packages")
		set(_directml_ort_package "${_directml_package_dir}/microsoft.ml.onnxruntime.directml.1.18.1.nupkg")
		set(_directml_dml_package "${_directml_package_dir}/microsoft.ai.directml.1.14.1.nupkg")
		set(_directml_ort_extract "${HIGH_RES_GENERATOR_BINARY_DIR}/onnxruntime-directml-ort-extract")
		set(_directml_dml_extract "${HIGH_RES_GENERATOR_BINARY_DIR}/onnxruntime-directml-dml-extract")
		file(MAKE_DIRECTORY "${_directml_package_dir}")

		if(NOT EXISTS "${_directml_ort_package}")
			file(DOWNLOAD
				"https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.directml/1.18.1/microsoft.ml.onnxruntime.directml.1.18.1.nupkg"
				"${_directml_ort_package}"
				EXPECTED_HASH SHA256=51273348e0edc53d50a68fdddf29f142cdb9eca5c688d0233334c3295ebae595
				SHOW_PROGRESS
				STATUS _directml_ort_status)
			list(GET _directml_ort_status 0 _directml_ort_code)
			if(NOT _directml_ort_code EQUAL 0)
				file(REMOVE "${_directml_ort_package}")
			endif()
		endif()
		if(NOT EXISTS "${_directml_dml_package}")
			file(DOWNLOAD
				"https://api.nuget.org/v3-flatcontainer/microsoft.ai.directml/1.14.1/microsoft.ai.directml.1.14.1.nupkg"
				"${_directml_dml_package}"
				EXPECTED_HASH SHA256=8ce4dda384fedd2994f101806c82899fdc85e8b236273bc934dd665c32a6bf2c
				SHOW_PROGRESS
				STATUS _directml_dml_status)
			list(GET _directml_dml_status 0 _directml_dml_code)
			if(NOT _directml_dml_code EQUAL 0)
				file(REMOVE "${_directml_dml_package}")
			endif()
		endif()

		if(EXISTS "${_directml_ort_package}" AND EXISTS "${_directml_dml_package}")
			file(ARCHIVE_EXTRACT INPUT "${_directml_ort_package}" DESTINATION "${_directml_ort_extract}")
			file(ARCHIVE_EXTRACT
				INPUT "${_directml_dml_package}"
				DESTINATION "${_directml_dml_extract}"
				PATTERNS
					"bin/x64-win/DirectML.dll"
					"LICENSE.txt"
					"LICENSE-CODE.txt"
					"ThirdPartyNotices.txt")
			file(MAKE_DIRECTORY
				"${_directml_runtime_root}/include"
				"${_directml_runtime_root}/lib"
				"${_directml_runtime_root}/bin")
			file(COPY
				"${_directml_ort_extract}/build/native/include/"
				DESTINATION "${_directml_runtime_root}/include")
			file(COPY_FILE
				"${_directml_ort_extract}/runtimes/win-x64/native/onnxruntime.lib"
				"${_directml_runtime_root}/lib/onnxruntime.lib")
			file(COPY_FILE
				"${_directml_ort_extract}/runtimes/win-x64/native/onnxruntime.dll"
				"${_directml_runtime_root}/bin/onnxruntime.dll")
			file(COPY_FILE
				"${_directml_dml_extract}/bin/x64-win/DirectML.dll"
				"${_directml_runtime_root}/bin/DirectML.dll")
			file(COPY_FILE
				"${_directml_ort_extract}/LICENSE"
				"${_directml_runtime_root}/LICENSE.onnxruntime.txt")
			file(COPY_FILE
				"${_directml_ort_extract}/ThirdPartyNotices.txt"
				"${_directml_runtime_root}/ThirdPartyNotices.onnxruntime.txt")
			file(COPY_FILE
				"${_directml_dml_extract}/LICENSE.txt"
				"${_directml_runtime_root}/LICENSE.directml.txt")
			file(COPY_FILE
				"${_directml_dml_extract}/LICENSE-CODE.txt"
				"${_directml_runtime_root}/LICENSE-CODE.directml.txt")
			file(COPY_FILE
				"${_directml_dml_extract}/ThirdPartyNotices.txt"
				"${_directml_runtime_root}/ThirdPartyNotices.directml.txt")
			file(TOUCH "${_directml_marker}")
		endif()
	endif()
endif()

set(_directml_runtime_target "")
if(VCMI_USE_ONNXRUNTIME_DIRECTML
	AND EXISTS "${_directml_runtime_root}/include/dml_provider_factory.h"
	AND EXISTS "${_directml_runtime_root}/lib/onnxruntime.lib"
	AND EXISTS "${_directml_runtime_root}/bin/onnxruntime.dll"
	AND EXISTS "${_directml_runtime_root}/bin/DirectML.dll")
	add_library(onnxruntime_directml SHARED IMPORTED GLOBAL)
	set_target_properties(onnxruntime_directml PROPERTIES
		IMPORTED_LOCATION "${_directml_runtime_root}/bin/onnxruntime.dll"
		IMPORTED_IMPLIB "${_directml_runtime_root}/lib/onnxruntime.lib"
		INTERFACE_INCLUDE_DIRECTORIES "${_directml_runtime_root}/include")
	set(_directml_runtime_target onnxruntime_directml)
	set(_directml_runtime_available ON)
	message(STATUS "High-res generator face restoration: using DirectML ONNX Runtime")
elseif(VCMI_USE_ONNXRUNTIME_DIRECTML)
	message(WARNING "DirectML ONNX Runtime is unavailable; falling back to the CPU provider")
endif()

if(NOT _directml_runtime_available)
	find_package(onnxruntime CONFIG QUIET)
	if(onnxruntime_FOUND)
		set(_directml_runtime_target onnxruntime::onnxruntime)
		set(_directml_runtime_available ON)
		message(STATUS "High-res generator face restoration: using CPU ONNX Runtime")
	else()
		message(STATUS "High-res generator face restoration disabled: ONNX Runtime was not found")
	endif()
endif()

set(VCMI_HIGH_RES_DIRECTML_RUNTIME_ROOT "${_directml_runtime_root}" CACHE INTERNAL "")
set(VCMI_HIGH_RES_DIRECTML_RUNTIME_AVAILABLE "${_directml_runtime_available}" CACHE INTERNAL "")
set(VCMI_HIGH_RES_FACE_RUNTIME_TARGET "${_directml_runtime_target}" CACHE INTERNAL "")
