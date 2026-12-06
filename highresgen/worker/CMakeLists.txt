add_executable(vcmihighresgen_worker
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	"${HIGH_RES_GENERATOR_CORE_DIR}/highresgen-resources.qrc"
)
set_target_properties(vcmihighresgen_worker PROPERTIES AUTOMOC ON AUTORCC ON)

add_custom_command(
	TARGET vcmihighresgen_worker
	POST_BUILD
	COMMAND "${CMAKE_COMMAND}" -E make_directory
		"$<TARGET_FILE_DIR:vcmihighresgen_worker>/special-data"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different
		"${CMAKE_CURRENT_SOURCE_DIR}/../realesrgan_mvp/special-data/cprsmall-mask-atlas.png"
		"$<TARGET_FILE_DIR:vcmihighresgen_worker>/special-data/cprsmall-mask-atlas.png"
	VERBATIM
)
target_include_directories(vcmihighresgen_worker PRIVATE
	"${HIGH_RES_GENERATOR_CORE_DIR}"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${CMAKE_SOURCE_DIR}"
)
target_link_libraries(vcmihighresgen_worker
	PRIVATE
		vcmiHighResGeneratorCore
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Gui
		Qt${QT_VERSION_MAJOR}::Network
)

vcmi_set_output_dir(vcmihighresgen_worker "")

if(USING_CONAN)
	vcmi_copy_conan_runtime_deps(vcmihighresgen_worker)
endif()

highresgen_attach_worker_runtime(vcmihighresgen_worker)
