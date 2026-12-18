add_executable(vcmihighresgen_gui
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResDialogHelpers.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResDialogHelpers.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialogSource.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/SimpleHighResDialog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/SimpleHighResDialog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationController.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationController.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationControls.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationWebApi.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationStart.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationStatus.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResPerformanceSampler.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResPerformanceSampler.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/WorkerProcessController.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/WorkerProcessController.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/logging/HighResGuiLogTarget.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/logging/HighResGuiLogTarget.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingDialog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingDialog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingModel.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingModel.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingPreview.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/mappings/HighResMappingPreview.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/modding/HighResModCatalog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/modding/HighResModCatalog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/preview/HighResPreview.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/preview/HighResPreviewModel.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceList.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceModel.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceModel.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceTree.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceTreeData.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/HighResResourceTreeEditor.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/resources/highres-presets.qrc"
	"${CMAKE_CURRENT_SOURCE_DIR}/schemes/HighResSchemeDialog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/schemes/HighResSchemeDialog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/schemes/HighResSchemeManager.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/schemes/HighResSchemeManager.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/widgets/HighResWidgets.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/widgets/HighResWidgetsPreview.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/widgets/HighResWidgetsStatus.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/widgets/HighResWidgetsTree.cpp"
	"${HIGH_RES_GENERATOR_CORE_DIR}/highresgen-resources.qrc"
)
set_target_properties(vcmihighresgen_gui PROPERTIES AUTOMOC ON AUTORCC ON WIN32_EXECUTABLE ON)
target_include_directories(vcmihighresgen_gui PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${HIGH_RES_GENERATOR_CORE_DIR}"
	"${CMAKE_SOURCE_DIR}"
)
target_link_libraries(vcmihighresgen_gui
	PRIVATE
		highres_realesrgan_api
		vcmiHighResGeneratorCore
		Qt${QT_VERSION_MAJOR}::Network
		Qt${QT_VERSION_MAJOR}::Widgets
)
add_dependencies(vcmihighresgen_gui highres_realesrgan_core)

vcmi_set_output_dir(vcmihighresgen_gui "")

if(USING_CONAN)
	vcmi_copy_conan_runtime_deps(vcmihighresgen_gui)
	vcmi_deploy_qt_runtime(vcmihighresgen_gui)
endif()

highresgen_attach_gui_runtime(vcmihighresgen_gui)
