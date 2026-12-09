#----------------------------------------------------------------------
#
#  FindLibDeflate.cmake
#
#  Find the libdeflate library (https://github.com/ebiggers/libdeflate).
#
#  Sets LIBDEFLATE_FOUND, LIBDEFLATE_INCLUDE_DIRS and LIBDEFLATE_LIBRARIES.
#
#----------------------------------------------------------------------

find_path(LIBDEFLATE_INCLUDE_DIR
  NAMES libdeflate.h
  DOC "libdeflate include directory")
mark_as_advanced(LIBDEFLATE_INCLUDE_DIR)

find_library(LIBDEFLATE_LIBRARY
  NAMES deflate libdeflate
  DOC "libdeflate library")
mark_as_advanced(LIBDEFLATE_LIBRARY)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(LibDeflate
  REQUIRED_VARS LIBDEFLATE_LIBRARY LIBDEFLATE_INCLUDE_DIR)

if(LIBDEFLATE_FOUND)
  set(LIBDEFLATE_INCLUDE_DIRS "${LIBDEFLATE_INCLUDE_DIR}")
  set(LIBDEFLATE_LIBRARIES "${LIBDEFLATE_LIBRARY}")
endif()
