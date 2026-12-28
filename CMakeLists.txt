cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(EMBROIDERY_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_embroidery.c
        ${CMAKE_CURRENT_SOURCE_DIR}/embroidery.c
)

SET(EMBROIDERY_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)

add_filter(embroidery
        "${EMBROIDERY_SRC}"
        ""
        []
        ""
        "${EMBROIDERY_INC}"
        ""
        "1")
