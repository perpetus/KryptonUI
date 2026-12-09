# The contract between the browser and a platform UI module. Plain C, header
# only, so the browser host can include it without adopting C++23.
add_library(kr_abi INTERFACE)
target_include_directories(kr_abi INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")

# Compile the header as C once, so a C-only construct can't slip in unnoticed.
add_library(kr_abi_c_check OBJECT "${CMAKE_CURRENT_SOURCE_DIR}/check/abi_c_check.c")
target_link_libraries(kr_abi_c_check PRIVATE kr_abi)

# Compile each authoring header as the first and only include in both languages.
file(GLOB_RECURSE abi_parts RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include"
  CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/include/krypton_ui/abi/*.h")
foreach(header IN LISTS abi_parts)
  foreach(extension IN ITEMS c cpp)
    set(source "${CMAKE_CURRENT_BINARY_DIR}/check/${header}.${extension}")
    file(GENERATE OUTPUT "${source}" CONTENT "#include \"${header}\"\n")
    target_sources(kr_abi_c_check PRIVATE "${source}")
  endforeach()
endforeach()
if(MSVC)
  target_compile_options(kr_abi_c_check PRIVATE /W4 /WX)
else()
  target_compile_options(kr_abi_c_check PRIVATE -Wall -Wextra -Werror)
endif()
