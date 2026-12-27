set(REALESRGAN_ARCHIVE "${HIGH_RES_GENERATOR_CORE_DIR}/realesrgan-ncnn-vulkan-20220424-windows.zip")
set(REALESRGAN_SHA256 "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d")
set(REALESRGAN_RUNTIME_DIR "${HIGH_RES_GENERATOR_BINARY_DIR}/realesrgan-runtime" CACHE INTERNAL "")
set(REALESRGAN_MARKER "${REALESRGAN_RUNTIME_DIR}/.models-extracted" CACHE INTERNAL "")
set(REALESRGAN_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/Real-ESRGAN-LICENSE.txt" CACHE INTERNAL "")
set(REALESRGAN_NCNN_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/ncnn-LICENSE.txt" CACHE INTERNAL "")
set(REALESRGAN_REALSR_LICENSE "${HIGH_RES_GENERATOR_CORE_DIR}/realsr-ncnn-vulkan-LICENSE.txt" CACHE INTERNAL "")
set(HIGHRESGEN_COPY_STALE_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/CopyDirIfStale.cmake" CACHE INTERNAL "")

if(NOT EXISTS "${REALESRGAN_ARCHIVE}")
	message(FATAL_ERROR "Bundled Real-ESRGAN archive is missing: ${REALESRGAN_ARCHIVE}")
endif()

file(SIZE "${REALESRGAN_ARCHIVE}" _realesrgan_archive_size)
file(TIMESTAMP "${REALESRGAN_ARCHIVE}" _realesrgan_archive_mtime UTC)
set(_realesrgan_archive_sig "${_realesrgan_archive_size}:${_realesrgan_archive_mtime}")
if(NOT _realesrgan_archive_sig STREQUAL "${VCMI_REALESRGAN_VERIFIED_SIG}")
	file(SHA256 "${REALESRGAN_ARCHIVE}" REALESRGAN_ACTUAL_SHA256)
	if(NOT REALESRGAN_ACTUAL_SHA256 STREQUAL REALESRGAN_SHA256)
		message(FATAL_ERROR "Bundled Real-ESRGAN archive checksum mismatch")
	endif()
	set(VCMI_REALESRGAN_VERIFIED_SIG "${_realesrgan_archive_sig}" CACHE INTERNAL "")
endif()

add_custom_command(
	OUTPUT "${REALESRGAN_MARKER}"
	COMMAND "${CMAKE_COMMAND}" -E rm -rf "${REALESRGAN_RUNTIME_DIR}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${REALESRGAN_RUNTIME_DIR}"
	COMMAND "${CMAKE_COMMAND}" -E chdir "${REALESRGAN_RUNTIME_DIR}"
		"${CMAKE_COMMAND}" -E tar xf "${REALESRGAN_ARCHIVE}" models
	COMMAND "${CMAKE_COMMAND}" -E touch "${REALESRGAN_MARKER}"
	DEPENDS "${REALESRGAN_ARCHIVE}" "${CMAKE_CURRENT_LIST_FILE}"
	COMMENT "Extracting bundled Real-ESRGAN models"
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

# Runtime paths are defined here; inference runtimes are attached to the GUI target
# so models and ONNX/DirectML DLLs are always deployed alongside the executables.
function(highresgen_attach_inference_runtime target)
	add_dependencies(${target} highresgen-runtime)
	add_custom_command(
		TARGET ${target} POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan"
		COMMAND "${CMAKE_COMMAND}" -E rm -f
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan/realesrgan-ncnn-vulkan.exe"
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan/vcomp140.dll"
			"$<TARGET_FILE_DIR:${target}>/highres/realesrgan/README_windows.md"
		COMMAND "${CMAKE_COMMAND}"
			"-DSRC_DIR=${REALESRGAN_RUNTIME_DIR}/models"
			"-DDST_DIR=$<TARGET_FILE_DIR:${target}>/highres/realesrgan/models"
			"-DSOURCE_STAMP=${REALESRGAN_MARKER}"
			"-DSTAMP_FILE=$<TARGET_FILE_DIR:${target}>/highres/realesrgan/.models-copied"
			-P "${HIGHRESGEN_COPY_STALE_SCRIPT}"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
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

function(highresgen_attach_gui_runtime target)
	highresgen_attach_inference_runtime(${target})
	if(HIGHRES_STANDALONE)
		add_custom_command(
			TARGET ${target} POST_BUILD
			COMMAND "${CMAKE_COMMAND}" -E make_directory
				"$<TARGET_FILE_DIR:${target}>/config"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different
				"${VCMI_ROOT_DIR}/config/filesystem.json"
				"$<TARGET_FILE_DIR:${target}>/config/filesystem.json"
			COMMENT "Copying VCMI filesystem.json for standalone mode"
			VERBATIM
		)
	endif()
	add_custom_command(
		TARGET ${target} POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/highres"
		COMMAND "${CMAKE_COMMAND}" -E remove_directory
			"$<TARGET_FILE_DIR:${target}>/highres/config"
		COMMAND "${CMAKE_COMMAND}" -P "${HIGH_RES_GENERATOR_DIR}/cmake/CreateLink.cmake"
			"${HIGH_RES_GENERATOR_DIR}/config"
			"$<TARGET_FILE_DIR:${target}>/highres/config"
		COMMENT "Linking high-resolution config directory"
		VERBATIM
	)
	add_custom_command(
		TARGET ${target} POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/highres/web"
			"$<TARGET_FILE_DIR:${target}>/highres/web/main"
			"$<TARGET_FILE_DIR:${target}>/highres/web/animation-mapping"
			"$<TARGET_FILE_DIR:${target}>/highres/web/cutout-boundary"
			"$<TARGET_FILE_DIR:${target}>/highres/web/contour"
			"$<TARGET_FILE_DIR:${target}>/highres/web/def-pairing"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/index.html"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.svg"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.png"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.ico"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/gui-placeholder.html"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/contour-workbench.js"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/contour-workbench.css"
			"$<TARGET_FILE_DIR:${target}>/highres/web"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/def-pairing/src/shared/MappingPanel.js"
			"$<TARGET_FILE_DIR:${target}>/highres/web/mapping-panel.js"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/gui"
			"$<TARGET_FILE_DIR:${target}>/highres/web/main"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/animation-mapping/web"
			"$<TARGET_FILE_DIR:${target}>/highres/web/animation-mapping"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/cutout-boundary/web"
			"$<TARGET_FILE_DIR:${target}>/highres/web/cutout-boundary"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/contour/web"
			"$<TARGET_FILE_DIR:${target}>/highres/web/contour"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/def-pairing/web"
			"$<TARGET_FILE_DIR:${target}>/highres/web/def-pairing"
		COMMENT "Copying high-resolution web assets"
		VERBATIM
	)
endfunction()

function(highresgen_install_runtime)
	install(
		TARGETS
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
			"${REALESRGAN_LICENSE}"
			"${REALESRGAN_NCNN_LICENSE}"
			"${REALESRGAN_REALSR_LICENSE}"
		DESTINATION "${BIN_DIR}/highres/realesrgan"
	)
	install(
		FILES
			"${HIGH_RES_GENERATOR_DIR}/realesrgan_mvp/special-data/cprsmall-mask-atlas.png"
		DESTINATION "${BIN_DIR}/special-data"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_DIR}/config/"
		DESTINATION "${DATA_DIR}/config"
	)
	if(HIGHRES_STANDALONE)
		install(
			FILES "${VCMI_ROOT_DIR}/config/filesystem.json"
			DESTINATION "${DATA_DIR}/config"
		)
	endif()
	install(
		FILES
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/index.html"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.svg"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.png"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/favicon.ico"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/gui-placeholder.html"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/contour-workbench.js"
			"${HIGH_RES_GENERATOR_CORE_DIR}/web/contour-workbench.css"
		DESTINATION "${BIN_DIR}/highres/web"
	)
	install(
		FILES
			"${HIGH_RES_GENERATOR_CORE_DIR}/editors/def-pairing/src/shared/MappingPanel.js"
		RENAME "mapping-panel.js"
		DESTINATION "${BIN_DIR}/highres/web"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_CORE_DIR}/web/gui/"
		DESTINATION "${BIN_DIR}/highres/web/main"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_CORE_DIR}/editors/animation-mapping/web/"
		DESTINATION "${BIN_DIR}/highres/web/animation-mapping"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_CORE_DIR}/editors/cutout-boundary/web/"
		DESTINATION "${BIN_DIR}/highres/web/cutout-boundary"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_CORE_DIR}/editors/contour/web/"
		DESTINATION "${BIN_DIR}/highres/web/contour"
	)
	install(
		DIRECTORY "${HIGH_RES_GENERATOR_CORE_DIR}/editors/def-pairing/web/"
		DESTINATION "${BIN_DIR}/highres/web/def-pairing"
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
