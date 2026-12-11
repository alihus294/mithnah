# mithnah_storage: durable file primitive (work order 3-0): atomic replace with last-good copy, corrupt-aside, transient retry,
# one serial lock per file. The OS calls sit behind FileOps (file_ops.h); memory_file_ops is the fault-injecting test double.
if(WIN32)
  set(_storage_platform win_file_ops.cpp)
else()
  set(_storage_platform posix_file_ops.cpp)
endif()
mithnah_add_core_module(storage SOURCES file_ops.cpp atomic_file.cpp memory_file_ops.cpp ${_storage_platform})
