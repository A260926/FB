include_directories (BEFORE "${GD_SOURCE_DIR}/src" "${CMAKE_BINARY_DIR}")

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
	pkg_check_modules(LIBEXIF QUIET libexif)
endif()

SET(TESTS_FILES
	gif
	scale_bench
	blur_bench
	uhdr
	gif_rewrite
)

if (PNG_FOUND)
	LIST(APPEND TESTS_FILES
		arc crop
		ctx_image_advanced ctx_image_basic ctx_image_blend_modes
		curvedrectangle curveto fillandstroke
		gradient_art gradient_operators composite_operators
		save_restore
		path_api path_arcfillimage path_imagesource path_pattern
		patharc pathclip pathnegativearc
		vector2d_pattern_filter
		smiley smileylarge tiger tigerclipped
		gif_frames tgaread
	)

	if (FREETYPE_FOUND)
		LIST(APPEND TESTS_FILES text_pattern text_curve)
	endif (FREETYPE_FOUND)

	if (JPEG_FOUND)
		LIST(APPEND TESTS_FILES copyrotated flip nnquant imagescale scale_entropy_visual_check)
	endif (JPEG_FOUND)
endif (PNG_FOUND)

if (JPEG_FOUND)
	LIST(APPEND TESTS_FILES resize)
endif (JPEG_FOUND)

if (TIFF_FOUND)
	LIST(APPEND TESTS_FILES	tiffread tiff_write_pages)
	if (PNG_FOUND)
		LIST(APPEND TESTS_FILES tiff_pages)
	endif (PNG_FOUND)
endif (TIFF_FOUND)

if (HEIF_FOUND)
	LIST(APPEND TESTS_FILES	png2heif)
endif (HEIF_FOUND)

if (WEBP_FOUND)
	LIST(APPEND TESTS_FILES webp_rewrite)
	if (PNG_FOUND)
		LIST(APPEND TESTS_FILES webp_frames)
	endif (PNG_FOUND)
endif (WEBP_FOUND)

if (JXL_FOUND)
	LIST(APPEND TESTS_FILES jxl_create_anim jxl_create_anim_vector)
	if (PNG_FOUND)
		LIST(APPEND TESTS_FILES jxl_frames)
	endif (PNG_FOUND)
endif (JXL_FOUND)

if (BUILD_SHARED_LIBS)
	set(GD_LINK_LIB ${GD_LIB})
else()
	set(GD_LINK_LIB ${GD_LIB_STATIC})
endif()

FOREACH(test_name ${TESTS_FILES})
	add_executable(${test_name} "${test_name}.c")
	target_link_libraries (${test_name} ${GD_LINK_LIB})
ENDFOREACH(test_name)

if(JPEG_FOUND AND LIBEXIF_FOUND)
	add_executable(metadata_libexif metadata_libexif.c)
	target_include_directories(metadata_libexif PRIVATE ${LIBEXIF_INCLUDE_DIRS})
	target_compile_options(metadata_libexif PRIVATE ${LIBEXIF_CFLAGS_OTHER})
	target_link_directories(metadata_libexif PRIVATE ${LIBEXIF_LIBRARY_DIRS})
	target_link_libraries(metadata_libexif ${GD_LINK_LIB} ${LIBEXIF_LIBRARIES})
	if(PNG_FOUND)
		target_compile_definitions(metadata_libexif PRIVATE HAVE_PNG)
	endif()
else()
	message(STATUS "libexif or JPEG not found; libexif metadata example will be skipped")
endif()

# Add libraries *after* we've called add_executable on all the tests.

if (WIN32 AND NOT MINGW AND NOT MSYS)
	add_executable(windows WIN32 "windows.c")
	target_link_libraries (windows ${GD_LINK_LIB})
else (WIN32 AND NOT MINGW AND NOT MSYS)
	if (MINGW OR MSYS)
		add_executable(windows "windows.c")
		add_definitions("-mwindows")
		target_link_libraries(windows ${GD_LINK_LIB} stdc++ gdi32)
	endif (MINGW OR MSYS)
endif (WIN32 AND NOT MINGW AND NOT MSYS)
