# Include both notices in standalone Windows binaries.
set(LICENSE_ROOT "${CMAKE_CURRENT_LIST_DIR}")
configure_file("${LICENSE_ROOT}/licenses.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/licenses.rc" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/licenses.rc" PROPERTIES
  OBJECT_DEPENDS "${LICENSE_ROOT}/LICENSE;${LICENSE_ROOT}/THIRD_PARTY_NOTICES.md")
