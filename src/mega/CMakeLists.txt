# SPDX-License-Identifier: Apache-2.0
# Radium Download Manager — Isolated MEGA Download Module

add_library(radium_mega STATIC
    mega_api.cpp
    mega_crypto.cpp
    mega_downloader.cpp
    mega_engine.cpp
    mega_node.cpp
    mega_resume.cpp
    mega_transfer.cpp
    mega_url_parser.cpp
)

target_include_directories(radium_mega PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

if(WIN32)
    target_link_libraries(radium_mega PUBLIC winhttp bcrypt)
endif()
