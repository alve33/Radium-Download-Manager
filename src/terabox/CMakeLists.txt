# SPDX-License-Identifier: Apache-2.0
# Radium Download Manager — Isolated TeraBox Download Module

add_library(radium_terabox STATIC
    terabox_api.cpp
    terabox_auth.cpp
    terabox_downloader.cpp
    terabox_engine.cpp
    terabox_node.cpp
    terabox_resume.cpp
    terabox_share.cpp
    terabox_transfer.cpp
    terabox_url_parser.cpp
)

target_include_directories(radium_terabox PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)

if(WIN32)
    target_link_libraries(radium_terabox PUBLIC winhttp bcrypt)
endif()
