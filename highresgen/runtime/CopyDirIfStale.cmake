if(NOT DEFINED SRC_DIR OR NOT DEFINED DST_DIR OR NOT DEFINED STAMP_FILE)
	message(FATAL_ERROR "CopyDirIfStale.cmake requires SRC_DIR, DST_DIR, and STAMP_FILE")
endif()

set(_needs_copy TRUE)
if(EXISTS "${STAMP_FILE}" AND EXISTS "${DST_DIR}")
	if(DEFINED SOURCE_STAMP AND EXISTS "${SOURCE_STAMP}")
		if(NOT "${SOURCE_STAMP}" IS_NEWER_THAN "${STAMP_FILE}")
			set(_needs_copy FALSE)
		endif()
	else()
		set(_needs_copy FALSE)
	endif()
endif()

if(_needs_copy)
	file(MAKE_DIRECTORY "${DST_DIR}")
	execute_process(
		COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SRC_DIR}" "${DST_DIR}"
		RESULT_VARIABLE _copy_res
	)
	if(NOT _copy_res EQUAL 0)
		message(FATAL_ERROR "Failed to copy ${SRC_DIR} to ${DST_DIR} (exit code ${_copy_res})")
	endif()
	file(TOUCH "${STAMP_FILE}")
endif()
