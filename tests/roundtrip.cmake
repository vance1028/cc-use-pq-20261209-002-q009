set(snapshot "${OUTPUT}")
set(suffix 0)
while(EXISTS "${snapshot}" OR EXISTS "${snapshot}.pending")
  math(EXPR suffix "${suffix} + 1")
  set(snapshot "${OUTPUT}-${suffix}")
endwhile()

execute_process(COMMAND "${PROGRAM}" plan "${CASE}"
  RESULT_VARIABLE status OUTPUT_VARIABLE plan ERROR_VARIABLE diagnostics)
if(NOT status EQUAL 0 OR NOT plan MATCHES "coverage=solvable")
  message(FATAL_ERROR "Plan failed: ${plan} ${diagnostics}")
endif()
execute_process(COMMAND "${PROGRAM}" reconstruct "${CASE}" "${snapshot}"
  RESULT_VARIABLE status OUTPUT_VARIABLE reconstruction ERROR_VARIABLE diagnostics)
if(NOT status EQUAL 0 OR NOT reconstruction MATCHES "status=accepted")
  message(FATAL_ERROR "Reconstruction failed: ${reconstruction} ${diagnostics}")
endif()
execute_process(COMMAND "${PROGRAM}" verify "${CASE}" "${snapshot}"
  RESULT_VARIABLE status OUTPUT_VARIABLE audit ERROR_VARIABLE diagnostics)
if(NOT status EQUAL 0 OR NOT audit MATCHES "status=accepted")
  message(FATAL_ERROR "Verification failed: ${audit} ${diagnostics}")
endif()
message(STATUS "${audit}")
