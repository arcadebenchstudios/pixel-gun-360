# Wrapper around upstream xsdk.cmake that drops -lstdc++ for pure-C titles
# when built with the fast C-only toolchain (scripts/finish_c_toolchain.sh).
include("${CMAKE_CURRENT_LIST_DIR}/../third_party/xsdk/cmake/xsdk.cmake")

if(NOT EXISTS "${XSDK_PREFIX}g++")
	set(XSDK_LINK_LIBRARIES "-Wl,--start-group <LINK_LIBRARIES> ${XSDK_ROOT}/build/libxsdk.a -lc -lm -lgcc -Wl,--end-group")
	set(CMAKE_C_LINK_EXECUTABLE
		"<CMAKE_C_COMPILER> <FLAGS> <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> ${XSDK_LINK_LIBRARIES}")
endif()
