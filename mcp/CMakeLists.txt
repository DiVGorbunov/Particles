# particles_tool: what the MCP server (server.mjs) needs from the engine, as a WebAssembly module
# for Node: the description of every module and renderer, and checking an effect with the
# engine's own loader and simulation. Has no Qt and no rendering.

add_executable(particles_tool engine_tool.cpp)
target_link_libraries(particles_tool PRIVATE Particles::Engine embind)
particles_set_compile_options(particles_tool)

set_target_properties(particles_tool PROPERTIES
    SUFFIX ".mjs"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/mcp"
)
target_link_options(particles_tool PRIVATE
    "SHELL:-s MODULARIZE=1"
    "SHELL:-s EXPORT_ES6=1"
    "SHELL:-s ENVIRONMENT=node"
    "SHELL:-s ALLOW_MEMORY_GROWTH=1"
)
