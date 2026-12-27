set(_highres_gtest_targets "")
if(TARGET gtest AND TARGET gtest_main)
	set(_highres_gtest_targets gtest gtest_main)
else()
	find_package(GTest QUIET)
	if(GTest_FOUND)
		set(_highres_gtest_targets GTest::gtest GTest::gtest_main)
	elseif(DEFINED VCMI_ROOT_DIR AND EXISTS "${VCMI_ROOT_DIR}/test/googletest/CMakeLists.txt")
		set(gtest_force_shared_crt ON CACHE BOOL "Use shared (DLL) run-time lib even when Google Test is built as static lib." FORCE)
		add_subdirectory(
			"${VCMI_ROOT_DIR}/test/googletest"
			"${CMAKE_CURRENT_BINARY_DIR}/googletest"
			EXCLUDE_FROM_ALL
		)
		set(_highres_gtest_targets gtest gtest_main)
	endif()
endif()

if(NOT _highres_gtest_targets)
	message(STATUS "highresgen tests skipped: GTest not found")
	return()
endif()

set(HIGHRES_TEST_SOURCES
	AnimationFrameMappingTest.cpp
	H3PaletteTest.cpp
)

if(TARGET Qt6::Gui OR TARGET Qt5::Gui)
	list(APPEND HIGHRES_TEST_SOURCES
		FlagPortComposerTest.cpp
		ForegroundComposerTest.cpp
		HighResMaskTest.cpp
		MaskContourExtractorTest.cpp
		ImageDenoiserTest.cpp
		ImageQuantizerTest.cpp
		HeroInfoSkillIconsTest.cpp
		SpellIntComposerTest.cpp
		InterfaceKeyingTest.cpp
		SpecializedMappingTest.cpp
		HighResEstimationPredictorTest.cpp
		HighResGenerationMetadataTest.cpp
	)
endif()

add_executable(vcmihighrestest ${HIGHRES_TEST_SOURCES})
target_include_directories(vcmihighrestest
	PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}"
		"${HIGH_RES_GENERATOR_DIR}"
		"${HIGH_RES_GENERATOR_CORE_DIR}"
		"${HIGH_RES_GENERATOR_DIR}/realesrgan_mvp/src"
		"${VCMI_ROOT_DIR}"
)
target_compile_definitions(vcmihighrestest
	PRIVATE
		NOMINMAX
		WIN32_LEAN_AND_MEAN
		HIGHRES_TESTDATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/testdata"
)
target_link_libraries(vcmihighrestest
	PRIVATE
		${_highres_gtest_targets}
		vcmiHighResGeneration
		highres_realesrgan_api
		highres_xbrz
		ZLIB::ZLIB
)

if(COMMAND vcmi_set_output_dir)
	vcmi_set_output_dir(vcmihighrestest "")
endif()
if(USING_CONAN AND COMMAND vcmi_copy_conan_runtime_deps)
	vcmi_copy_conan_runtime_deps(vcmihighrestest)
endif()

add_test(NAME vcmihighrestest COMMAND vcmihighrestest)
