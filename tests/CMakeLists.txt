# Test tree. Nothing here is edited when a module adds tests (CONVENTIONS section 2b):
#   tests/unit/CMakeLists.txt            tests of core/common and the app smoke test
#   tests/unit/<module>/CMakeLists.txt   a module's own unit tests (prayer, time, hijri, events ...), picked up when present
#   tests/golden/CMakeLists.txt          tests that read the committed fixtures in this directory, picked up when present
# Each of those files calls mithnah_add_unit_test() (cmake/MithnahModules.cmake).
add_subdirectory(unit)

file(GLOB _unit_children RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/unit" LIST_DIRECTORIES true CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/unit/*")
list(SORT _unit_children)
foreach(_child IN LISTS _unit_children)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/unit/${_child}/CMakeLists.txt")
    add_subdirectory("unit/${_child}")
  endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/golden/CMakeLists.txt")
  add_subdirectory(golden)
endif()
