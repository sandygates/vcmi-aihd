# Image processing shared by generation, editors, and unit tests.
set(VCMI_HIGH_RES_IMAGE_CORE_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/CutoutBoundaryConfig.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/FlagPortComposer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/FlagPortMaskBuilder.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/ForegroundComposer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/ForegroundComposerInternal.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/ForegroundComposerMask.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/HeroInfoSkillIcons.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/InterfaceKeying.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/InterfaceKeyingHelpers.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/InterfaceKeyingInternal.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/SpellIntComposer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/composition/UnSpecialtyComposer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/imaging/HighResMask.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/imaging/ImageDenoiser.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/segmentation/GrabCutRefiner.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/segmentation/OpenCVGrabCut.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/segmentation/ProjectionCutout.cpp"
)

set(VCMI_HIGH_RES_QT_INCLUDE_DIRS
	"$<TARGET_PROPERTY:Qt${QT_VERSION_MAJOR}::Core,INTERFACE_INCLUDE_DIRECTORIES>"
	"$<TARGET_PROPERTY:Qt${QT_VERSION_MAJOR}::Gui,INTERFACE_INCLUDE_DIRECTORIES>"
)

add_library(vcmiHighResImageCore STATIC ${VCMI_HIGH_RES_IMAGE_CORE_SOURCES})
target_include_directories(vcmiHighResImageCore
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}"
	PRIVATE
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/include"
		"${CMAKE_SOURCE_DIR}/lib"
		"${CMAKE_SOURCE_DIR}/vcmiqt"
		${VCMI_HIGH_RES_QT_INCLUDE_DIRS}
)
target_link_libraries(vcmiHighResImageCore
	PUBLIC
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Gui
)

add_library(vcmiHighResRealEsrganInference STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/inference/RealESRGANUpscaler.cpp"
)
target_include_directories(vcmiHighResRealEsrganInference
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}"
		${VCMI_HIGH_RES_QT_INCLUDE_DIRS}
	PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/ncnn/src"
)
target_link_libraries(vcmiHighResRealEsrganInference
	PUBLIC
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Gui
	PRIVATE
		ncnn
)

add_library(vcmiHighResFaceRestoration STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/inference/GFPGANFaceRestorer.cpp"
)
target_include_directories(vcmiHighResFaceRestoration
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}"
		${VCMI_HIGH_RES_QT_INCLUDE_DIRS}
	PRIVATE
		"${CMAKE_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}/include"
)
target_link_libraries(vcmiHighResFaceRestoration
	PUBLIC
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Gui
)
target_compile_definitions(vcmiHighResFaceRestoration
	PRIVATE
		NOMINMAX
		WIN32_LEAN_AND_MEAN
)
if(VCMI_HIGH_RES_FACE_RUNTIME_TARGET)
	target_sources(vcmiHighResFaceRestoration PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/facedetection/facedetectcnn.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/facedetection/facedetectcnn-data.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/facedetection/facedetectcnn-model.cpp"
	)
	target_link_libraries(vcmiHighResFaceRestoration
		PRIVATE
			${VCMI_HIGH_RES_FACE_RUNTIME_TARGET}
	)
	target_compile_definitions(vcmiHighResFaceRestoration
		PRIVATE
			VCMI_INPROCESS_GFPGAN
	)
	if(VCMI_HIGH_RES_DIRECTML_RUNTIME_AVAILABLE)
		target_compile_definitions(vcmiHighResFaceRestoration
			PRIVATE
				VCMI_ONNXRUNTIME_DIRECTML
		)
	endif()
endif()

# Generation owns inference and generator orchestration.
set(VCMI_HIGH_RES_GENERATION_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/animation/HighResAnimationCatalog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/animation/HighResDefAnimationDecoder.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/animation/HighResDefAnimationDecoder.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/backend/HighResBackendPipeline.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/catalog/HighResResourceCategories.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/catalog/HighResResourceCategoryRules.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/catalog/HighResResourceCategoryRules.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/catalog/HighResResourceDiscovery.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResGenerationEstimate.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationModel.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationModel.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationPredictor.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationPredictor.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationSamples.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationSamples.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/estimation/HighResEstimationTypes.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResAlgorithmCatalog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResAlgorithmCatalog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationState.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationRuntimeState.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResGenerationTypes.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/HighResModGenerator.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResGenerationCommon.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResForegroundRules.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResFrameAnalysis.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResGenerationHelpers.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResGenerationMetadata.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/internal/HighResGenerationNaming.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/lifecycle/HighResGenerationLifecycle.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/legacy/HighResPcxDecoder.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/legacy/HighResPcxDecoder.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/output/HighResGenerationOutput.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/output/HighResGenerationModRepository.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/output/HighResGenerationPaths.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResBackendBenchmark.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectCoordinator.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectCoordinator.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResMemoryBudget.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectAnimation.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectForeground.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectFrame.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectFrame.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectPipeline.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectRun.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectRuntime.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectTypes.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectStages.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResDirectTaskTypes.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/pipeline/HighResTaskQueue.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/preparation/HighResGenerationPreparation.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/preparation/HighResInferenceSetup.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/preparation/HighResInterfacePreparation.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/reporting/HighResGenerationProgress.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/reporting/HighResGenerationReporting.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/reporting/HighResGenerationTiming.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/upscale/HighResUpscaleCache.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/upscale/HighResUpscaleCache.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/upscale/HighResUpscaleService.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/generation/upscale/HighResUpscaleService.h"
)

add_library(vcmiHighResGeneration STATIC ${VCMI_HIGH_RES_GENERATION_SOURCES})
set_target_properties(vcmiHighResGeneration PROPERTIES AUTOMOC ON)
target_include_directories(vcmiHighResGeneration
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}"
		"${CMAKE_SOURCE_DIR}"
		${VCMI_HIGH_RES_QT_INCLUDE_DIRS}
	PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/ncnn/src"
)
target_link_libraries(vcmiHighResGeneration
	PUBLIC
		vcmiHighResImageCore
		vcmiHighResRealEsrganInference
		vcmiHighResFaceRestoration
		highres_xbrz
		vcmi
		Qt${QT_VERSION_MAJOR}::Core
		Qt${QT_VERSION_MAJOR}::Gui
	PRIVATE
		vcmiqt
		ncnn
)
target_compile_definitions(vcmiHighResGeneration PUBLIC VCMI_INPROCESS_REALESRGAN)

# Browser-based editors depend on generation but are not part of image-only tests.
add_library(vcmiHighResEditors STATIC
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebModule.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebAssets.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebAssets.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebAccessLog.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebAccessLog.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebServer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebServer.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResStaticWebModule.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResStaticWebModule.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResContourEditorModule.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResContourEditorModule.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResGuiEditorServer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResGuiEditorServer.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/web/HighResWebTypes.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/editors/animation-mapping/AnimationMappingEditorServer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/editors/cutout-boundary/CutoutBoundaryEditorServer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/editors/def-pairing/DefPairingEditorServer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/editors/def-pairing/DefPairingEditorServer.h"
	"${CMAKE_CURRENT_SOURCE_DIR}/third-party/cpp-httplib/httplib.h"
)
set_target_properties(vcmiHighResEditors PROPERTIES AUTOMOC ON)
target_include_directories(vcmiHighResEditors PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(vcmiHighResEditors
	PUBLIC
		vcmiHighResGeneration
	PRIVATE
		Qt${QT_VERSION_MAJOR}::Network
		ZLIB::ZLIB
)
target_compile_definitions(vcmiHighResEditors
	PUBLIC
		CPPHTTPLIB_ZLIB_SUPPORT
	PRIVATE
		VCMI_HIGHRES_CORE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

# Preserve the original aggregate target for existing consumers.
add_library(vcmiHighResGeneratorCore INTERFACE)
target_link_libraries(vcmiHighResGeneratorCore
	INTERFACE
		vcmiHighResGeneration
		vcmiHighResEditors
)
