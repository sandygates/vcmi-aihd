set(REALESRGAN_ARCHIVE "${HIGH_RES_GENERATOR_CORE_DIR}/realesrgan-ncnn-vulkan-20220424-windows.zip")
set(REALESRGAN_SHA256 "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d")
set(REALESRGAN_RUNTIME_DIR "${HIGH_RES_GENERATOR_BINARY_DIR}/realesrgan-runtime" CACHE INTERNAL "")
set(REALESRGAN_MARKER "${REALESRGAN_RUNTIME_DIR}/.extracted")
set(REALESRGAN_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/Real-ESRGAN-LICENSE.txt" CACHE INTERNAL "")
set(REALESRGAN_NCNN_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/ncnn-LICENSE.txt" CACHE INTERNAL "")
set(REALESRGAN_REALSR_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/realsr-ncnn-vulkan-LICENSE.txt" CACHE INTERNAL "")

if(NOT EXISTS "${REALESRGAN_ARCHIVE}")
	message(FATAL_ERROR "Bundled Real-ESRGAN archive is missing: ${REALESRGAN_ARCHIVE}")
endif()

file(SHA256 "${REALESRGAN_ARCHIVE}" REALESRGAN_ACTUAL_SHA256)
if(NOT REALESRGAN_ACTUAL_SHA256 STREQUAL REALESRGAN_SHA256)
	message(FATAL_ERROR "Bundled Real-ESRGAN archive checksum mismatch")
endif()

add_custom_command(
	OUTPUT "${REALESRGAN_MARKER}"
	COMMAND "${CMAKE_COMMAND}" -E rm -rf "${REALESRGAN_RUNTIME_DIR}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${REALESRGAN_RUNTIME_DIR}"
	COMMAND "${CMAKE_COMMAND}" -E chdir "${REALESRGAN_RUNTIME_DIR}"
		"${CMAKE_COMMAND}" -E tar xf "${REALESRGAN_ARCHIVE}"
	COMMAND "${CMAKE_COMMAND}" -E rm -f
		"${REALESRGAN_RUNTIME_DIR}/input.jpg"
		"${REALESRGAN_RUNTIME_DIR}/input2.jpg"
		"${REALESRGAN_RUNTIME_DIR}/onepiece_demo.mp4"
		"${REALESRGAN_RUNTIME_DIR}/vcomp140d.dll"
	COMMAND "${CMAKE_COMMAND}" -E touch "${REALESRGAN_MARKER}"
	DEPENDS "${REALESRGAN_ARCHIVE}"
	COMMENT "Extracting bundled Real-ESRGAN"
	VERBATIM
)

add_custom_target(highresgen-runtime DEPENDS "${REALESRGAN_MARKER}")

set(GFPGAN_MODEL_URL
	"https://github.com/harisreedhar/Face-Upscalers-ONNX/releases/download/Models/GFPGANv1.4.onnx")
set(GFPGAN_MODEL_SHA256 "6548e54cbcf248af385248f0c1193b359c37a0f98b836282b09cf48af4fd2b73")
set(GFPGAN_MODEL_PATH "" CACHE FILEPATH
	"Path to a GFPGAN ONNX model for hero portrait face restoration")
option(VCMI_DOWNLOAD_GFPGAN_MODEL
	"Download the optional GFPGAN ONNX model during configuration" OFF)
set(GFPGAN_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/GFPGAN-LICENSE.txt" CACHE INTERNAL "")
set(FACEDETECTION_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/facedetection/LICENSE" CACHE INTERNAL "")

if(NOT GFPGAN_MODEL_PATH)
	set(_bundled_gfpgan_model
		"${HIGH_RES_GENERATOR_CORE_DIR}/gfpgan/models/GFPGANv1.4.onnx")
	if(EXISTS "${_bundled_gfpgan_model}")
		set(GFPGAN_MODEL_PATH "${_bundled_gfpgan_model}")
	endif()
endif()

if(NOT GFPGAN_MODEL_PATH AND VCMI_DOWNLOAD_GFPGAN_MODEL)
	set(GFPGAN_MODEL_PATH "${HIGH_RES_GENERATOR_BINARY_DIR}/gfpgan-runtime/models/GFPGANv1.4.onnx")
	if(NOT EXISTS "${GFPGAN_MODEL_PATH}")
		file(MAKE_DIRECTORY "${HIGH_RES_GENERATOR_BINARY_DIR}/gfpgan-runtime/models")
		file(DOWNLOAD "${GFPGAN_MODEL_URL}" "${GFPGAN_MODEL_PATH}"
			EXPECTED_HASH SHA256=${GFPGAN_MODEL_SHA256}
			SHOW_PROGRESS
			STATUS _gfpgan_download_status)
		list(GET _gfpgan_download_status 0 _gfpgan_download_code)
		if(NOT _gfpgan_download_code EQUAL 0)
			list(GET _gfpgan_download_status 1 _gfpgan_download_error)
			file(REMOVE "${GFPGAN_MODEL_PATH}")
			message(FATAL_ERROR "Failed to download GFPGAN model: ${_gfpgan_download_error}")
		endif()
	endif()
endif()

# Runtime paths are defined here, but target-specific packaging commands are
# attached from the worker directory after the worker target exists.
function(highresgen_attach_worker_runtime target)
	add_dependencies(${target} highresgen-runtime)
	add_custom_command(
		TARGET ${target} POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${REALESRGAN_RUNTIME_DIR}/models"
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan/models"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${REALESRGAN_RUNTIME_DIR}/realesrgan-ncnn-vulkan.exe"
			"${REALESRGAN_RUNTIME_DIR}/vcomp140.dll"
			"${REALESRGAN_RUNTIME_DIR}/README_windows.md"
			"${REALESRGAN_LICENSE}"
			"${REALESRGAN_NCNN_LICENSE}"
			"${REALESRGAN_REALSR_LICENSE}"
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan"
		COMMENT "Copying bundled Real-ESRGAN"
		VERBATIM
	)
	if(VCMI_HIGH_RES_DIRECTML_RUNTIME_AVAILABLE)
		add_custom_command(
			TARGET ${target} POST_BUILD
			COMMAND "${CMAKE_COMMAND}" -E rm -f
				"$<TARGET_FILE_DIR:${target}>/onnxruntime_providers_shared.dll"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different
				"${VCMI_HIGH_RES_DIRECTML_RUNTIME_ROOT}/bin/onnxruntime.dll"
				"${VCMI_HIGH_RES_DIRECTML_RUNTIME_ROOT}/bin/DirectML.dll"
				"$<TARGET_FILE_DIR:${target}>"
			VERBATIM
		)
	endif()
	if(GFPGAN_MODEL_PATH AND EXISTS "${GFPGAN_MODEL_PATH}")
		add_custom_command(
			TARGET ${target} POST_BUILD
			COMMAND "${CMAKE_COMMAND}" -E make_directory
				"$<TARGET_FILE_DIR:${target}>/highres/gfpgan/models"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different
				"${GFPGAN_MODEL_PATH}"
				"$<TARGET_FILE_DIR:${target}>/highres/gfpgan/models"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different
				"${GFPGAN_LICENSE}"
				"$<TARGET_FILE_DIR:${target}>/highres/gfpgan/GFPGAN-LICENSE.txt"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different
				"${FACEDETECTION_LICENSE}"
				"$<TARGET_FILE_DIR:${target}>/highres/gfpgan/libfacedetection-LICENSE.txt"
			COMMENT "Copying optional GFPGAN face restoration model"
			VERBATIM
		)
	endif()
endfunction()

function(highresgen_install_runtime)
	install(
		TARGETS
			vcmihighresgen_worker
			vcmihighresgen_gui
			highres_realesrgan_core
		DESTINATION "${BIN_DIR}"
	)
	install(
		DIRECTORY "${REALESRGAN_RUNTIME_DIR}/models"
		DESTINATION "${BIN_DIR}/highres/realesrgan"
	)
	install(
		FILES
			"${REALESRGAN_RUNTIME_DIR}/realesrgan-ncnn-vulkan.exe"
			"${REALESRGAN_RUNTIME_DIR}/vcomp140.dll"
			"${REALESRGAN_RUNTIME_DIR}/README_windows.md"
			"${REALESRGAN_LICENSE}"
			"${REALESRGAN_NCNN_LICENSE}"
			"${REALESRGAN_REALSR_LICENSE}"
		DESTINATION "${BIN_DIR}/highres/realesrgan"
	)
	if(VCMI_HIGH_RES_DIRECTML_RUNTIME_AVAILABLE)
		install(
			FILES
				"${VCMI_HIGH_RES_DIRECTML_RUNTIME_ROOT}/bin/onnxruntime.dll"
				"${VCMI_HIGH_RES_DIRECTML_RUNTIME_ROOT}/bin/DirectML.dll"
			DESTINATION "${BIN_DIR}"
		)
	endif()
	if(GFPGAN_MODEL_PATH AND EXISTS "${GFPGAN_MODEL_PATH}")
		install(FILES "${GFPGAN_MODEL_PATH}" DESTINATION "${BIN_DIR}/highres/gfpgan/models")
		install(FILES "${GFPGAN_LICENSE}" DESTINATION "${BIN_DIR}/highres/gfpgan")
		install(
			FILES "${FACEDETECTION_LICENSE}"
			RENAME "libfacedetection-LICENSE.txt"
			DESTINATION "${BIN_DIR}/highres/gfpgan"
		)
	endif()
endfunction()
