cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(LIBG722_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_g722.c
)

# libg722.a as build_thirdparties.sh builds it: libg722's decoder only.
SET(LIBG722_LIBS
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/libg722.a
)

SET(LIBG722_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/libg722
)

add_filter(libg722
        "${LIBG722_SRC}"
        "${LIBG722_LIBS}"
        []
        ""
        "${LIBG722_INC}"
        ""
        "1")
