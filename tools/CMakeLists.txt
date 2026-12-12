# ================================
# 	ROBLOX ENGINE REWRITE
#
# 	CMakeLists.txt - standalone-configurable ShaderCompiler host tool.
# ================================
cmake_minimum_required(VERSION 3.24)
project(ShaderCompiler LANGUAGES CXX)

add_executable(ShaderCompiler ShaderCompiler/main.cpp)
target_compile_features(ShaderCompiler PRIVATE cxx_std_17)
if(MSVC)
	target_compile_options(ShaderCompiler PRIVATE /W4)
endif()
