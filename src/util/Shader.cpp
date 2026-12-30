/**
 * @file Shader.cpp
 * @brief Parse, compile, link, and release shader programs.
 */
#include "util/Shader.h"
#include "util/PathResolver.h"
#include "util/SourceText.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <sstream>
#include <stdexcept>

static const int ERR_LOG_SIZE = 512;

/// Where an included file is: beside the shader, or for a game with its own folder in the engine's shaders/.
static std::filesystem::path findInclude(const std::filesystem::path &beside)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(beside, error))
    {
        // The same place from the last folder named shaders.
        const std::string text = beside.lexically_normal().generic_string();
        const std::string folder = "/shaders/";
        const size_t at = text.rfind(folder);
        const auto shared = at == std::string::npos
                                ? std::filesystem::path()
                                : std::filesystem::path(PathResolver::GetResourcePath() + "shaders/" + text.substr(at + folder.size()));
        if (std::filesystem::is_regular_file(shared, error))
        {
            return shared;
        }
    }
    return beside;
}

/// Text of the file an `#include "path"` line names, relative to the shader. Included files can't include others.
/// The driver's messages call the file by the number of that line (see ShaderMistake).
static std::string readInclude(const std::string &line, const std::string &shaderPath, int number)
{
    const size_t open = line.find('"');
    const size_t close = line.rfind('"');
    if (open == std::string::npos || close == open)
    {
        throw std::runtime_error("Shader include needs a path in quotes: " + shaderPath);
    }
    const auto path = findInclude(std::filesystem::path(shaderPath).parent_path() / line.substr(open + 1, close - open - 1));
    if (!SourceText::HasDraft(path.string()) && !std::filesystem::is_regular_file(path))
    {
        throw std::runtime_error("line " + std::to_string(number) + ": there is no file " + path.string());
    }
    return "#line 1 " + std::to_string(number) + '\n' + SourceText::Read(path.string()) + '\n';
}

static ShaderProgramSource parseShader(const std::string &filepath)
{
    std::istringstream stream(SourceText::Read(filepath));

    enum class ShaderType
    {
        NONE = -1,
        VERTEX = 0,
        FRAGMENT = 1
    };
    std::string line;
    std::stringstream ss[2];
    ShaderType type = ShaderType::NONE;
    int number = 0;
    while (getline(stream, line))
    {
        ++number;
        if (line.find("#shader vertex") != std::string::npos)
        {
            type = ShaderType::VERTEX;
        }
        else if (line.find("#shader fragment") != std::string::npos)
        {
            type = ShaderType::FRAGMENT;
        }
        else if (type != ShaderType::NONE && line.rfind("#include", 0) == 0)
        {
            ss[(int)type] << readInclude(line, filepath, number) << "#line " << number + 1 << " 0\n";
        }
        else if (type != ShaderType::NONE)
        {
            ss[(int)type] << line << '\n';
            if (line.rfind("#version", 0) == 0)
            {
                // The driver's messages then name the line in the file, not in the section.
                ss[(int)type] << "#line " << number + 1 << '\n';
            }
        }
        else if (line.find_first_not_of(" \t\r") != std::string::npos && line.find("//") != 0)
        {
            throw std::runtime_error("line " + std::to_string(number) + ": Shader content precedes a section marker: " + filepath);
        }
    }

    if (ss[0].str().empty() || ss[1].str().empty())
    {
        throw std::runtime_error("Shader requires vertex and fragment sections: " + filepath);
    }

    return {ss[0].str(), ss[1].str()};
}

/// @param quiet Someone is typing the source and sees the error where they type
static unsigned int compileShader(std::string source, int type, bool quiet)
{
    unsigned int shader;
    const char *src = source.c_str();
    shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, NULL);
    glCompileShader(shader);

    int success;
    char infoLog[ERR_LOG_SIZE];
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    if (!success)
    {
        glGetShaderInfoLog(shader, 512, NULL, infoLog);
        // any new shader types need to be handled here and in the parser above
        const char *shader_type = type == GL_VERTEX_SHADER ? "VERTEX" : "FRAGMENT";
        if (!quiet)
        {
            std::cerr << "ERROR::SHADER::" << shader_type << "::COMPILATION_FAILED\n"
                      << infoLog << std::endl;
        }
        glDeleteShader(shader);
        throw std::runtime_error(std::string("Shader compilation failed: ") + infoLog);
    }
    return shader;
}

static unsigned int linkShaders(unsigned int vertexShader, unsigned int fragmentShader)
{
    unsigned int id = glCreateProgram();
    glAttachShader(id, vertexShader);
    glAttachShader(id, fragmentShader);
    glLinkProgram(id);

    // error checking
    int success;
    char infoLog[ERR_LOG_SIZE];
    glGetProgramiv(id, GL_LINK_STATUS, &success);
    if (!success)
    {
        glGetProgramInfoLog(id, 512, NULL, infoLog);
        std::cout << "ERROR::SHADER::LINKING_FAILED\n"
                  << infoLog << std::endl;
        glDeleteProgram(id);
        std::string message = std::string("Shader linking failed: ") + infoLog;
        for (const char *name : {"objectColor", "lightColor", "lightPos"})
        {
            if (message.find(name) != std::string::npos)
            {
                message += "\nA shader for scene objects gets " + std::string(name) + " from #include \"include/Object.glsl\" and " +
                           "PassObjectData() in its vertex section: see \"Shaders for scene objects\" in API_CONTRACTS.md.";
                break;
            }
        }
        throw std::runtime_error(message);
    }

    return id;
}

Shader::Shader(const std::string &filepath) : path(filepath)
{
    ShaderProgramSource source = parseShader(filepath);
    unsigned int vertexShader = 0;
    unsigned int fragmentShader = 0;
    try
    {
        const bool quiet = SourceText::HasDraft(filepath);
        vertexShader = compileShader(source.VertexSource, GL_VERTEX_SHADER, quiet);
        fragmentShader = compileShader(source.FragmentSource, GL_FRAGMENT_SHADER, quiet);
        ID = linkShaders(vertexShader, fragmentShader);
    }
    catch (...)
    {
        if (vertexShader)
        {
            glDeleteShader(vertexShader);
        }
        if (fragmentShader)
        {
            glDeleteShader(fragmentShader);
        }
        throw;
    }
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
}

Shader::~Shader()
{
    glDeleteProgram(ID);
}

void Shader::SetUniforms(std::unordered_map<UniformWrapper, Uniform> uniforms)
{
    for (std::pair<UniformWrapper, Uniform> pair : uniforms)
    {
        std::string name = pair.first.name;
        UniformTypeMap type = pair.first.type;
        Uniform u = pair.second;

        switch (type)
        {
        case UniformTypeMap::b:
            SetBool(name, std::get<bool>(u));
            break;
        case UniformTypeMap::i:
            SetInt(name, std::get<int>(u));
            break;
        case UniformTypeMap::f:
            SetFloat(name, std::get<float>(u));
            break;
        case UniformTypeMap::vec2:
            SetVec2(name, std::get<glm::vec2>(u));
            break;
        case UniformTypeMap::vec3:
            SetVec3(name, std::get<glm::vec3>(u));
            break;
        case UniformTypeMap::vec4:
            SetVec4(name, std::get<glm::vec4>(u));
            break;
        case UniformTypeMap::mat2:
            SetMat2(name, std::get<glm::mat2>(u));
            break;
        case UniformTypeMap::mat3:
            SetMat3(name, std::get<glm::mat3>(u));
            break;
        case UniformTypeMap::mat4:
            SetMat4(name, std::get<glm::mat4>(u));
            break;
        default:
            std::cerr << "Invalid Uniform Type!" << std::endl;
            break;
        }
    }
}
