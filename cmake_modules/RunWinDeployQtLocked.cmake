get_filename_component(_target_dir "${TARGET_FILE}" DIRECTORY)
get_filename_component(_target_name "${TARGET_FILE}" NAME_WE)
set(_stamp_file "${_target_dir}/.windeployqt_${_target_name}.stamp")
set(_has_qwindows FALSE)
if(EXISTS "${_target_dir}/platforms/qwindows.dll" OR EXISTS "${_target_dir}/platforms/qwindowsd.dll")
	set(_has_qwindows TRUE)
endif()

if(NOT "$ENV{VCMI_FORCE_WINDEPLOYQT}" STREQUAL "1" AND _has_qwindows AND EXISTS "${_stamp_file}")
	file(READ "${_stamp_file}" _recorded_tool)
	string(STRIP "${_recorded_tool}" _recorded_tool)
	if(_recorded_tool STREQUAL "${WINDEPLOYQT}")
		return()
	endif()
endif()

file(LOCK "${LOCK_FILE}" TIMEOUT 300)

execute_process(
    COMMAND "${WINDEPLOYQT}"
        --no-compiler-runtime
        --no-translations
        "${TARGET_FILE}"
    RESULT_VARIABLE windeployqt_result
)

if(NOT windeployqt_result EQUAL 0)
    file(LOCK "${LOCK_FILE}" RELEASE)
    message(FATAL_ERROR
        "windeployqt failed with exit code ${windeployqt_result}")
endif()

file(WRITE "${_stamp_file}" "${WINDEPLOYQT}\n")
file(LOCK "${LOCK_FILE}" RELEASE)
