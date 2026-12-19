cmake_minimum_required(VERSION 3.18)
project(xge_android C)

add_library(xge_android SHARED
	../../single/xge.c
	xge_android_main.c
)

# Share the source tree include paths with desktop and static builds.
set(XGE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
file(STRINGS "${XGE_ROOT}/config/includes.rsp" XGE_INCLUDES REGEX "^-I")
foreach(flag IN LISTS XGE_INCLUDES)
    string(SUBSTRING "${flag}" 2 -1 relative)
    target_include_directories(xge_android PRIVATE "${XGE_ROOT}/${relative}")
endforeach()

target_compile_definitions(xge_android PRIVATE
	SOKOL_GLES3
	XGE_NO_AUDIO
)

target_link_libraries(xge_android
	GLESv3
	EGL
	android
	log
	m
)
