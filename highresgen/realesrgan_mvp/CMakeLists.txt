cmake_minimum_required(VERSION 3.20)

project(HighResRealEsrganMvp LANGUAGES CXX)

option(HIGHRES_REALESRGAN_BUILD_EXECUTABLES "Build Real-ESRGAN applications" ON)
option(HIGHRES_REALESRGAN_BUILD_TESTS "Build Real-ESRGAN tests" ON)

if(NOT WIN32)
	message(FATAL_ERROR "The Real-ESRGAN MVP currently supports Windows only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

set(PIPELINE_NEXT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pipeline_next")
add_subdirectory("${PIPELINE_NEXT_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pipeline_next")

set(REALESRGAN_ARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/../core/realesrgan-ncnn-vulkan-20220424-windows.zip")
if(TARGET highresgen-runtime AND DEFINED REALESRGAN_RUNTIME_DIR AND DEFINED REALESRGAN_MARKER)
	set(_mvp_realesrgan_runtime_dir "${REALESRGAN_RUNTIME_DIR}")
	set(_mvp_realesrgan_marker "${REALESRGAN_MARKER}")
	set(_mvp_use_shared_runtime ON)
else()
	set(_mvp_realesrgan_runtime_dir "${CMAKE_CURRENT_BINARY_DIR}/realesrgan-runtime")
	set(_mvp_realesrgan_marker "${_mvp_realesrgan_runtime_dir}/.models-extracted")
	set(_mvp_use_shared_runtime OFF)
endif()
get_filename_component(_mvp_copy_stale_script "${CMAKE_CURRENT_SOURCE_DIR}/../runtime/CopyDirIfStale.cmake" ABSOLUTE)
set(CPRSMALL_MASK_ATLAS "${CMAKE_CURRENT_SOURCE_DIR}/special-data/cprsmall-mask-atlas.png")
set(STB_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../core/ncnn/src")
set(SHARED_JSON_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../client/lib/discord-presence/src")
set(HIGHRES_REALESRGAN_INPROCESS_TARGET "")

if(TARGET vcmiHighResRealEsrganInference)
	set(HIGHRES_REALESRGAN_INPROCESS_TARGET vcmiHighResRealEsrganInference)
else()
	find_package(Qt5 QUIET COMPONENTS Core Gui)
	if(Qt5_FOUND)
		if(NOT TARGET ncnn)
			set(NCNN_VULKAN ON CACHE BOOL "" FORCE)
			set(NCNN_BUILD_BENCHMARK OFF CACHE BOOL "" FORCE)
			set(NCNN_BUILD_TESTS OFF CACHE BOOL "" FORCE)
			set(NCNN_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
			set(NCNN_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
			set(NCNN_INSTALL_SDK OFF CACHE BOOL "" FORCE)
			set(NCNN_SHARED_LIB OFF CACHE BOOL "" FORCE)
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
				"${CMAKE_CURRENT_SOURCE_DIR}/../core/ncnn"
				"${CMAKE_CURRENT_BINARY_DIR}/ncnn"
			)
		endif()
		add_library(highres_realesrgan_inference STATIC
			"${CMAKE_CURRENT_SOURCE_DIR}/../core/generation/inference/RealESRGANUpscaler.cpp"
		)
		target_include_directories(highres_realesrgan_inference
			PUBLIC
				"${CMAKE_CURRENT_SOURCE_DIR}/../core"
				"$<TARGET_PROPERTY:Qt5::Core,INTERFACE_INCLUDE_DIRECTORIES>"
				"$<TARGET_PROPERTY:Qt5::Gui,INTERFACE_INCLUDE_DIRECTORIES>"
			PRIVATE
				"${STB_INCLUDE_DIR}"
		)
		target_link_libraries(highres_realesrgan_inference
			PUBLIC
				Qt5::Core
				Qt5::Gui
			PRIVATE
				ncnn
		)
		set(HIGHRES_REALESRGAN_INPROCESS_TARGET highres_realesrgan_inference)
	endif()
endif()

if(NOT HIGHRES_REALESRGAN_INPROCESS_TARGET)
	message(WARNING "In-process Real-ESRGAN is unavailable; real generation will not be supported.")
endif()

if(NOT EXISTS "${REALESRGAN_ARCHIVE}")
	message(FATAL_ERROR "Real-ESRGAN runtime archive is missing: ${REALESRGAN_ARCHIVE}")
endif()

if(NOT _mvp_use_shared_runtime)
	if(NOT EXISTS "${_mvp_realesrgan_marker}" OR "${REALESRGAN_ARCHIVE}" IS_NEWER_THAN "${_mvp_realesrgan_marker}")
		file(REMOVE_RECURSE "${_mvp_realesrgan_runtime_dir}")
		file(MAKE_DIRECTORY "${_mvp_realesrgan_runtime_dir}")
		file(ARCHIVE_EXTRACT
			INPUT "${REALESRGAN_ARCHIVE}"
			DESTINATION "${_mvp_realesrgan_runtime_dir}"
			PATTERNS
				"models/*"
		)
		file(TOUCH "${_mvp_realesrgan_marker}")
	endif()
endif()

add_library(highres_realesrgan_runtime STATIC
	src/ControlProtocol.cpp
	src/ControlPipeWorker.cpp
	src/DefAnimationClassifier.cpp
	src/DefAnimationClassifier.h
	src/DefCodec.cpp
	src/GenerationWorkerClient.cpp
	src/ImageCodec.cpp
	src/ImageMemoryCache.cpp
	src/LodArchive.cpp
	src/Manifest.cpp
	src/ManifestCodec.cpp
	src/ManifestRunner.cpp
	src/BlackBorder.h
	src/MappingProcessor.cpp
	src/MappingProcessor.h
	src/MvpStages.cpp
	src/PathUtils.cpp
	src/RealEsrganBackend.cpp
	src/RealEsrganProcess.cpp
	src/SeedVr2Backend.cpp
	src/SystemMetrics.cpp
	src/SystemMetrics.h
	src/StbImage.cpp
	src/TerrainTileUpscaler.cpp
	src/TerrainTileUpscaler.h
	src/WorkerProtocol.cpp
	src/ZipWriter.cpp
)

if(NOT TARGET highres_xbrz)
	add_library(highres_xbrz STATIC
		"${CMAKE_CURRENT_SOURCE_DIR}/../../client/filters/xBRZ/xbrz.cpp"
	)
	target_include_directories(highres_xbrz
		PUBLIC
			"${CMAKE_CURRENT_SOURCE_DIR}/../../client/filters/xBRZ"
	)
endif()

if(TARGET vcmiHighResImageCore)
	target_sources(highres_realesrgan_runtime PRIVATE
		src/SpecializedMapping.cpp
	)
	target_link_libraries(highres_realesrgan_runtime
		PRIVATE
			vcmiHighResImageCore
	)
	target_compile_definitions(highres_realesrgan_runtime
		PRIVATE
			HIGHRES_HAS_QT_COMPOSITION=1
	)
elseif(Qt5_FOUND)
	target_sources(highres_realesrgan_runtime PRIVATE
		src/SpecializedMapping.cpp
	)
	target_sources(highres_realesrgan_runtime PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/FlagPortComposer.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/FlagPortMaskBuilder.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/ForegroundComposer.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/ForegroundComposerInternal.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/ForegroundComposerMask.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/HeroInfoSkillIcons.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/InterfaceKeying.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/InterfaceKeyingHelpers.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/InterfaceKeyingInternal.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/SpellIntComposer.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/composition/UnSpecialtyComposer.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/imaging/HighResMask.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/imaging/ImageDenoiser.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/segmentation/GrabCutRefiner.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/segmentation/OpenCVGrabCut.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../core/segmentation/ProjectionCutout.cpp"
	)
	target_include_directories(highres_realesrgan_runtime
		PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/../core"
	)
	target_link_libraries(highres_realesrgan_runtime
		PRIVATE
			Qt5::Core
			Qt5::Gui
	)
	target_compile_definitions(highres_realesrgan_runtime
		PRIVATE
			HIGHRES_HAS_QT_COMPOSITION=1
	)
else()
	target_sources(highres_realesrgan_runtime PRIVATE
		src/SpecializedMappingStub.cpp
	)
endif()

if(ENABLE_PCH)
	set_source_files_properties(src/StbImage.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
	target_precompile_headers(highres_realesrgan_runtime PRIVATE
		<algorithm>
		<atomic>
		<chrono>
		<cstdint>
		<filesystem>
		<fstream>
		<functional>
		<map>
		<memory>
		<mutex>
		<optional>
		<sstream>
		<string>
		<thread>
		<unordered_map>
		<vector>
	)
endif()

if(HIGHRES_REALESRGAN_INPROCESS_TARGET)
	target_sources(highres_realesrgan_runtime PRIVATE
		src/InProcessRealEsrganBackend.cpp
	)
endif()

target_include_directories(highres_realesrgan_runtime
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
	PRIVATE
		"${SHARED_JSON_INCLUDE_DIR}"
)
add_library(highres_realesrgan_api ALIAS highres_realesrgan_runtime)

target_include_directories(highres_realesrgan_runtime
	SYSTEM PRIVATE
		"${STB_INCLUDE_DIR}"
)

target_compile_definitions(highres_realesrgan_runtime
	PRIVATE
		NOMINMAX
		WIN32_LEAN_AND_MEAN
		_CRT_SECURE_NO_WARNINGS
)

target_link_libraries(highres_realesrgan_runtime
	PUBLIC
		highres_pipeline_next
		highres_xbrz
	PRIVATE
		Threads::Threads
		bcrypt
		ZLIB::ZLIB
)

if(HIGHRES_REALESRGAN_INPROCESS_TARGET)
	target_link_libraries(highres_realesrgan_runtime
		PRIVATE
			${HIGHRES_REALESRGAN_INPROCESS_TARGET}
	)
	target_compile_definitions(highres_realesrgan_runtime
		PRIVATE
			HIGHRES_REALESRGAN_HAS_INPROCESS=1
	)
endif()

if(VCMI_HIGH_RES_FACE_RUNTIME_TARGET)
	if(TARGET vcmiHighResFaceRestoration)
		target_link_libraries(highres_realesrgan_runtime
			PRIVATE
				vcmiHighResFaceRestoration
		)
		target_compile_definitions(highres_realesrgan_runtime
			PRIVATE
				HIGHRES_REALESRGAN_HAS_GFPGAN=1
		)
	endif()
endif()

function(add_highres_realesrgan_app target source)
	add_executable(${target}
		${source}
	)
	target_compile_definitions(${target}
		PRIVATE
			NOMINMAX
			WIN32_LEAN_AND_MEAN
	)
	target_link_libraries(${target}
		PRIVATE
			highres_realesrgan_runtime
	)
	if(_mvp_use_shared_runtime)
		add_dependencies(${target} highresgen-runtime)
	endif()
	add_custom_command(
		TARGET ${target}
		POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/realesrgan"
		COMMAND "${CMAKE_COMMAND}" -E rm -f
			"$<TARGET_FILE_DIR:${target}>/realesrgan/realesrgan-ncnn-vulkan.exe"
			"$<TARGET_FILE_DIR:${target}>/realesrgan/vcomp140.dll"
			"$<TARGET_FILE_DIR:${target}>/realesrgan/README_windows.md"
		COMMAND "${CMAKE_COMMAND}"
			"-DSRC_DIR=${_mvp_realesrgan_runtime_dir}/models"
			"-DDST_DIR=$<TARGET_FILE_DIR:${target}>/realesrgan/models"
			"-DSOURCE_STAMP=${_mvp_realesrgan_marker}"
			"-DSTAMP_FILE=$<TARGET_FILE_DIR:${target}>/realesrgan/.models-copied"
			-P "${_mvp_copy_stale_script}"
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/special-data"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${CPRSMALL_MASK_ATLAS}"
			"$<TARGET_FILE_DIR:${target}>/special-data/cprsmall-mask-atlas.png"
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_FILE_DIR:${target}>/seedvr2"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${CMAKE_CURRENT_SOURCE_DIR}/src/seedvr2/vcmi_seedvr2_worker.py"
			"$<TARGET_FILE_DIR:${target}>/seedvr2/vcmi_seedvr2_worker.py"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${CMAKE_CURRENT_SOURCE_DIR}/src/seedvr2/vcmi_kandinsky_sr_worker.py"
			"$<TARGET_FILE_DIR:${target}>/seedvr2/vcmi_kandinsky_sr_worker.py"
		COMMAND "${CMAKE_COMMAND}" -E copy_if_different
			"${CMAKE_CURRENT_SOURCE_DIR}/src/seedvr2/vcmi_flux2_refine_worker.py"
			"$<TARGET_FILE_DIR:${target}>/seedvr2/vcmi_flux2_refine_worker.py"
	)
endfunction()

if(HIGHRES_REALESRGAN_BUILD_EXECUTABLES)
	add_highres_realesrgan_app(highres_realesrgan_mvp src/main.cpp)
	add_highres_realesrgan_app(highres_realesrgan_core src/CoreMain.cpp)
	add_executable(highres_def_classifier
		src/DefClassifierMain.cpp
	)
	target_compile_definitions(highres_def_classifier
		PRIVATE
			NOMINMAX
			WIN32_LEAN_AND_MEAN
	)
	target_link_libraries(highres_def_classifier
		PRIVATE
			highres_realesrgan_runtime
	)
endif()

if(HIGHRES_REALESRGAN_BUILD_TESTS AND HIGHRES_REALESRGAN_BUILD_EXECUTABLES)
	add_executable(highres_realesrgan_core_tests
		tests/CoreGeneratorTest.cpp
	)
	target_include_directories(highres_realesrgan_core_tests
		PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
	)
	target_link_libraries(highres_realesrgan_core_tests
		PRIVATE
			highres_realesrgan_runtime
			highres_xbrz
			ZLIB::ZLIB
	)
	if(TARGET vcmiHighResFaceRestoration)
		target_link_libraries(highres_realesrgan_core_tests
			PRIVATE
				vcmiHighResFaceRestoration
		)
	endif()

	enable_testing()
	add_test(NAME highres_realesrgan_mvp_help COMMAND highres_realesrgan_mvp --help)
	add_test(NAME highres_realesrgan_core_help COMMAND highres_realesrgan_core --help)
	add_test(NAME highres_def_classifier_self_test COMMAND highres_def_classifier --self-test)
	add_test(
		NAME highres_realesrgan_core_tests
		COMMAND highres_realesrgan_core_tests $<TARGET_FILE:highres_realesrgan_core>
	)
endif()
