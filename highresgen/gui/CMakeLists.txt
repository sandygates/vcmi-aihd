set(highres_TRANSLATIONS_DIR "translation")
set(highres_TS
	"${highres_TRANSLATIONS_DIR}/chinese.ts"
	"${highres_TRANSLATIONS_DIR}/tchinese.ts"
)
set(highres_QM "")
set(highres_TRANSLATION_RESOURCES "")
if(ENABLE_TRANSLATIONS)
	if(TARGET Qt5::Core)
		file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${highres_TRANSLATIONS_DIR}")
		set_source_files_properties(${highres_TS} PROPERTIES OUTPUT_LOCATION "${highres_TRANSLATIONS_DIR}")
		qt5_add_translation(highres_QM ${highres_TS})

		set(highres_translations_qrc "${CMAKE_CURRENT_BINARY_DIR}/highres_translations.qrc")
		list(APPEND highres_TRANSLATION_RESOURCES "${highres_translations_qrc}")

		set(rccQmFiles "")
		foreach(qmFile ${highres_QM})
			get_filename_component(qmFileName "${qmFile}" NAME)
			string(APPEND rccQmFiles "<file alias=\"${highres_TRANSLATIONS_DIR}/${qmFileName}\">${qmFile}</file>\n")
		endforeach()
		file(WRITE "${highres_translations_qrc}"
"<!DOCTYPE RCC>
<RCC version=\"1.0\">
<qresource prefix=\"/highres\">
${rccQmFiles}
</qresource>
</RCC>"
		)
	endif()
endif()

set(highres_gui_ICON "")
if(WIN32)
	set(VCMI_FILE_DESCRIPTION "VCMI AI HD Workbench")
	set(VCMI_ORIGINAL_FILENAME "vcmihighresgen_gui.exe")
	set(VCMI_ICON_RESOURCE "IDI_ICON1 ICON \"${CMAKE_CURRENT_SOURCE_DIR}/resources/vcmihighresgen.ico\"")
	set(highres_gui_ICON "${CMAKE_CURRENT_BINARY_DIR}/vcmihighresgen_gui_versioninfo.rc")
	configure_file("${HIGH_RES_GENERATOR_DIR}/cmake/WindowsFileInfo.rc.in" "${highres_gui_ICON}" @ONLY)
endif()

add_executable(vcmihighresgen_gui
	"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResDialogHelpers.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResDialogHelpers.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResLocalization.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/common/HighResLocalization.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/dialog/HighResModDialogSource.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationController.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationController.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationControls.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationScope.cpp"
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
	${highres_gui_ICON}
	${highres_QM}
	${highres_TRANSLATION_RESOURCES}
)
set_target_properties(vcmihighresgen_gui PROPERTIES AUTOMOC ON AUTORCC ON WIN32_EXECUTABLE ON)
if(ENABLE_TRANSLATIONS AND QT_VERSION_MAJOR GREATER_EQUAL 6)
	qt_add_translations(vcmihighresgen_gui
		TS_FILES ${highres_TS}
		RESOURCE_PREFIX "/highres/${highres_TRANSLATIONS_DIR}"
		INCLUDE_DIRECTORIES
			${CMAKE_CURRENT_BINARY_DIR}
	)
endif()
target_include_directories(vcmihighresgen_gui PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}"
	"${HIGH_RES_GENERATOR_CORE_DIR}"
	"${VCMI_ROOT_DIR}"
)
target_link_libraries(vcmihighresgen_gui
	PRIVATE
		highres_realesrgan_api
		vcmiHighResGeneratorCore
		Qt${QT_VERSION_MAJOR}::Network
		Qt${QT_VERSION_MAJOR}::Widgets
)
if(ENABLE_PCH)
	target_precompile_headers(vcmihighresgen_gui PRIVATE
		<algorithm>
		<chrono>
		<cstdint>
		<functional>
		<memory>
		<optional>
		<string>
		<vector>
		<QApplication>
		<QCheckBox>
		<QComboBox>
		<QDialog>
		<QDir>
		<QFile>
		<QFileInfo>
		<QGroupBox>
		<QHBoxLayout>
		<QHeaderView>
		<QImage>
		<QJsonArray>
		<QJsonDocument>
		<QJsonObject>
		<QLabel>
		<QLineEdit>
		<QList>
		<QMainWindow>
		<QMap>
		<QMessageBox>
		<QObject>
		<QPainter>
		<QPixmap>
		<QPlainTextEdit>
		<QProgressBar>
		<QPushButton>
		<QSet>
		<QSettings>
		<QSplitter>
		<QString>
		<QStringList>
		<QTimer>
		<QTreeWidget>
		<QVBoxLayout>
		<QVector>
		<QWidget>
	)
endif()
add_dependencies(vcmihighresgen_gui highres_realesrgan_core)

vcmi_set_output_dir(vcmihighresgen_gui "")

if(USING_CONAN)
	vcmi_copy_conan_runtime_deps(vcmihighresgen_gui)
	vcmi_deploy_qt_runtime(vcmihighresgen_gui)
endif()

highresgen_attach_gui_runtime(vcmihighresgen_gui)
