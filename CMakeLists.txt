cmake_minimum_required(VERSION 3.16)
project(saf_blit C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(SAF_BLIT_WARNINGS -Wall -Wextra -Werror)

# -DSAF_BLIT_SANITIZE=ON builds everything with ASan and UBSan, stopping at the first report.
option(SAF_BLIT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(SAF_BLIT_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(saf_blit src/saf_blit.c)
target_include_directories(saf_blit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(saf_blit PRIVATE ${SAF_BLIT_WARNINGS})
# The rotated, matrix and triangle draws need their multiplies and adds rounded one at a time,
# as 1.3's were;
# src/saf_blit.c says the same to compilers that read FP_CONTRACT.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(saf_blit PRIVATE -ffp-contract=off)
endif()
# cos and sin, for the rotated draws
if(UNIX AND NOT APPLE)
  target_link_libraries(saf_blit PUBLIC m)
endif()

# The public header has to compile on its own, as C99 and as C++.
add_library(saf_blit_header_c OBJECT test/header_alone.c)
target_include_directories(saf_blit_header_c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(saf_blit_header_c PRIVATE ${SAF_BLIT_WARNINGS} -pedantic)

add_library(saf_blit_header_cxx OBJECT test/header_alone.cpp)
target_include_directories(saf_blit_header_cxx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_options(saf_blit_header_cxx PRIVATE ${SAF_BLIT_WARNINGS} -pedantic)
set_target_properties(saf_blit_header_cxx PROPERTIES CXX_STANDARD 98 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)

include(CTest)
if(BUILD_TESTING)
  add_executable(test_saf_blit test/test_saf_blit.c)
  target_link_libraries(test_saf_blit PRIVATE saf_blit)
  target_compile_options(test_saf_blit PRIVATE ${SAF_BLIT_WARNINGS})
  target_compile_definitions(test_saf_blit PRIVATE
    SAF_BLIT_GOLDENS="${CMAKE_CURRENT_SOURCE_DIR}/testdata/goldens/saf13_blit.bin"
    SAF_BLIT_XFORM_GOLDENS="${CMAKE_CURRENT_SOURCE_DIR}/testdata/goldens/saf13_xform.bin")
  add_test(NAME saf_blit COMMAND test_saf_blit)
endif()
