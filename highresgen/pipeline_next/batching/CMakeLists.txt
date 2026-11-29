add_library(highres_pipeline_next_batching STATIC
	src/BatchingTransformStage.cpp
)

target_include_directories(highres_pipeline_next_batching
	PUBLIC
		"${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(highres_pipeline_next_batching
	PUBLIC
		highres_pipeline_next
		Threads::Threads
)

add_executable(highres_pipeline_batching_tests
	tests/BatchingTransformStageTest.cpp
)

target_link_libraries(highres_pipeline_batching_tests
	PRIVATE
		highres_pipeline_next_batching
)

add_test(NAME highres_pipeline_batching_tests COMMAND highres_pipeline_batching_tests)
