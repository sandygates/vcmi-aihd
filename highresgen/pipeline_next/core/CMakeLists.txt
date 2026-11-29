add_library(highres_pipeline_next STATIC
	src/Pipeline.cpp
	src/PipelineRegistry.cpp
)

target_include_directories(highres_pipeline_next
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(highres_pipeline_next
	PUBLIC
		Threads::Threads
)

add_executable(highres_pipeline_core_tests
	tests/CorePipelineTest.cpp
)

target_link_libraries(highres_pipeline_core_tests
	PRIVATE
		highres_pipeline_next
)

add_test(NAME highres_pipeline_core_tests COMMAND highres_pipeline_core_tests)
