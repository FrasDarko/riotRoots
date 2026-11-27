# Keep every expression shared with the shipped shader. Core 3.3 matches varyings by name
# and obtains sampler / uniform locations after linking. Attribute and output locations are legal.
file(READ "${input}" shader)
string(REPLACE "#version 450" "#version 330 core" shader "${shader}")
if(input MATCHES "[.]vert$")
    string(REGEX REPLACE "layout\\(location = [0-9]+\\) out " "out " shader "${shader}")
else()
    string(REGEX REPLACE "layout\\(location = [0-9]+\\) in " "in " shader "${shader}")
endif()
string(REGEX REPLACE "layout\\(set = [0-9]+, binding = [0-9]+\\) uniform" "uniform" shader "${shader}")
string(REGEX REPLACE "layout\\(set = [0-9]+, binding = [0-9]+, std140\\)" "layout(std140)" shader "${shader}")
# Expose the two small push blocks as core program uniforms. No material expression changes.
string(REGEX MATCH "layout\\(std140\\) uniform [A-Za-z]+ \\{([^}]+)\\};" block "${shader}")
if(block)
    string(REPLACE "    vec4 " "uniform vec4 " uniforms "${CMAKE_MATCH_1}")
    string(REPLACE "${block}" "${uniforms}" shader "${shader}")
endif()
file(WRITE "${output}" "${shader}")
