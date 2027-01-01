# x64-linux-shared with MPI enabled in the DUNE modules, used by the mpi-debug preset.
include("${CMAKE_CURRENT_LIST_DIR}/x64-linux-shared.cmake")

# vcpkg only hashes this file itself. Without this, a change of the included triplet would not rebuild anything.
list(APPEND VCPKG_HASH_ADDITIONAL_FILES "${CMAKE_CURRENT_LIST_DIR}/x64-linux-shared.cmake")

# The DUNE ports in the dune-gdt vcpkg registry configure with -DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE. vcpkg appends the
# options of the triplet after those of the port, and the last one wins. The modules have to agree with dune-gdt on
# HAVE_MPI, since it changes types in their headers, such as MPIHelper::MPICommunicator.
#
# The ports find the MPI implementation of the system, it is not part of the ABI hash: delete the vcpkg_installed
# directory and the binary cache of vcpkg after switching to another one.
if(PORT MATCHES "^dune-")
  list(APPEND VCPKG_CMAKE_CONFIGURE_OPTIONS "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=FALSE")
endif()
