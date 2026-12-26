cmake_minimum_required(VERSION 3.25)
project(pixelgun360 C)

option(PG_BUILD_TESTS "Build PG3D-2.7 port integration tests (host only)" OFF)
option(PG_HEADLESS "Build headless null-renderer binary (host only)" OFF)

set(PG3D_CORE_SOURCES
	src/pg3d_data.c
	src/pg3d_audio.c
	src/pg3d_sim.c
	engine/input/pg_input.c
	game/multiplayer/pg_multiplayer.c
)

if(XSDK)
	# Pure-C titles don't require libstdc++ when using the fast C-only stage1+newlib toolchain.
	if(NOT EXISTS "${XSDK_PREFIX}g++")
		set(CMAKE_C_LINK_EXECUTABLE
			"<CMAKE_C_COMPILER> <FLAGS> <CMAKE_C_LINK_FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> -Wl,--start-group <LINK_LIBRARIES> ${XSDK_ROOT}/build/libxsdk.a -lc -lm -lgcc -Wl,--end-group")
	endif()
	# Native Xbox 360 RGH/JTAG .xex build of Pixel Gun 3D 2.7 through xenosworks/xsdk + Xenos GPU
	add_executable(pixelgun360
		src/pg3d_main.c
		src/pg3d_render_xsdk.c
		${PG3D_CORE_SOURCES}
	)
	set_target_properties(pixelgun360 PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
	target_include_directories(pixelgun360 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	target_compile_options(pixelgun360 PRIVATE -Wall -Wextra -Werror -O2 -Wno-unused-parameter)

	# Compile GLSL 4.50 shaders through glslang -> SPIR-V -> xost -> Xenos microcode!
	xsdk_add_shaders(pixelgun360
		shaders/world.vert
		shaders/world.frag
		shaders/level.vert
		shaders/level.frag
		shaders/hud.vert
		shaders/hud.frag
		shaders/ui_tex.vert
		shaders/ui_tex.frag
	)
	xsdk_add_xex(pixelgun360
		TITLE_ID 0x50473336
		NAME "Pixel Gun 3D 2.7"
		VERSION 0.2.7.0
	)
else()
	if(PG_HEADLESS)
		add_executable(pixelgun360
			src/pg3d_main.c
			src/pg3d_render_null.c
			${PG3D_CORE_SOURCES}
		)
		set_target_properties(pixelgun360 PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
		target_include_directories(pixelgun360 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
		target_compile_options(pixelgun360 PRIVATE -Wall -Wextra -Werror -O2)
		target_link_libraries(pixelgun360 PRIVATE m)
	else()
		find_package(SDL2 REQUIRED)
		find_package(OpenGL REQUIRED)
		add_executable(pixelgun360
			src/pg3d_main.c
			src/pg3d_render_host.c
			${PG3D_CORE_SOURCES}
		)
		set_target_properties(pixelgun360 PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
		target_include_directories(pixelgun360 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" ${SDL2_INCLUDE_DIRS})
		target_compile_definitions(pixelgun360 PRIVATE PG_USE_SDL2=1)
		target_compile_options(pixelgun360 PRIVATE -Wall -Wextra -Werror -O2)
		target_link_libraries(pixelgun360 PRIVATE ${SDL2_LIBRARIES} OpenGL::GL m)
	endif()

	if(PG_BUILD_TESTS)
		enable_testing()
		add_executable(pg3d_tests
			tests/test_pg3d_port.c
			src/pg3d_render_null.c
			${PG3D_CORE_SOURCES}
		)
		set_target_properties(pg3d_tests PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
		target_include_directories(pg3d_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
		target_compile_options(pg3d_tests PRIVATE -Wall -Wextra -Werror -O2)
		target_link_libraries(pg3d_tests PRIVATE m)
		add_test(NAME pg3d_port_tests COMMAND pg3d_tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
	endif()
endif()
