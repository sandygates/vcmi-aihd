cmake_minimum_required(VERSION 3.20)

project(HighResRealEsrganMvp LANGUAGES CXX)

option(HIGHRES_REALESRGAN_BUILD_EXECUTABLES "Build Real-ESRGAN command-line tools" ON)
option(HIGHRES_REALESRGAN_BUILD_TESTS "Build Real-ESRGAN command-line tests" ON)

if(NOT WIN32)
	message(FATAL_ERROR "The Real-ESRGAN MVP currently supports Windows only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(PIPELINE_NEXT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../pipeline_next")
add_subdirectory("${PIPELINE_NEXT_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/pipeline_next")

set(REALESRGAN_ARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/../core/realesrgan-ncnn-vulkan-20220424-windows.zip")
set(REALESRGAN_RUNTIME_DIR "${CMAKE_CURRENT_BINARY_DIR}/realesrgan-runtime")
set(STB_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../core/ncnn/src")
set(SHARED_JSON_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../client/lib/discord-presence/src")

if(NOT EXISTS "${REALESRGAN_ARCHIVE}")
	message(FATAL_ERROR "Real-ESRGAN runtime archive is missing: ${REALESRGAN_ARCHIVE}")
endif()

file(MAKE_DIRECTORY "${REALESRGAN_RUNTIME_DIR}")
file(ARCHIVE_EXTRACT
	INPUT "${REALESRGAN_ARCHIVE}"
	DESTINATION "${REALESRGAN_RUNTIME_DIR}"
	PATTERNS
		"realesrgan-ncnn-vulkan.exe"
		"vcomp140.dll"
		"models/*"
)

add_library(highres_realesrgan_runtime STATIC
	src/ControlProtocol.cpp
	src/ControlPipeWorker.cpp
	src/DefCodec.cpp
	src/GenerationWorkerClient.cpp
	src/ImageCodec.cpp
	src/LodArchive.cpp
	src/Manifest.cpp
	src/ManifestCodec.cpp
	src/ManifestRunner.cpp
	src/MappingProcessor.cpp
	src/MappingProcessor.h
	src/MvpStages.cpp
	src/PathUtils.cpp
	src/RealEsrganProcess.cpp
	src/StbImage.cpp
	src/WorkerProtocol.cpp
	src/ZipWriter.cpp
)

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
	PRIVATE
		Threads::Threads
		bcrypt
)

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
	add_custom_command(
		TARGET ${target}
		POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/realesrgan"
		COMMAND "${CMAKE_COMMAND}" -E copy_directory
			"${REALESRGAN_RUNTIME_DIR}"
			"$<TARGET_FILE_DIR:${target}>/realesrgan"
	)
endfunction()

if(HIGHRES_REALESRGAN_BUILD_EXECUTABLES)
	add_highres_realesrgan_app(highres_realesrgan_mvp src/main.cpp)
	add_highres_realesrgan_app(highres_realesrgan_core src/CoreMain.cpp)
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
	)

	enable_testing()
	add_test(NAME highres_realesrgan_mvp_help COMMAND highres_realesrgan_mvp --help)
	add_test(NAME highres_realesrgan_core_help COMMAND highres_realesrgan_core --help)
	add_test(
		NAME highres_realesrgan_core_tests
		COMMAND highres_realesrgan_core_tests $<TARGET_FILE:highres_realesrgan_core>
	)
endif()
