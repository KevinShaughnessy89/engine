#include "ShaderProgram.hpp"

#include <fstream>
#include <set>
#include <tracy/Tracy.hpp>

#include "UniformName.hpp"
#include "core/PrecompiledHeader.hpp"

namespace {
void appendSource(const std::string& path, std::set<std::string>& included, std::string& source) {
    ZoneScoped;
    std::ifstream file(Config::ProjectRootDir + "/" + path);
    if (!file.is_open()) {
        std::cout << "ERROR::SHADER::FILE_NOT_SUCCESSFULLY_READ: " << path << std::endl;
        return;
    }

    std::string directory = path.substr(0, path.find_last_of('/') + 1);
    std::string line;
    for (int lineNumber = 1; std::getline(file, line); lineNumber++) {
        if (!line.starts_with("#include")) {
            source += line + "\n";
            continue;
        }
        size_t open = line.find('"');
        size_t close = line.rfind('"');
        std::string includePath = directory + line.substr(open + 1, close - open - 1);
        // Once each, so two files can both include a third.
        if (included.insert(includePath).second) {
            source += "#line 1\n";
            appendSource(includePath, included, source);
        }
        // Keeps the line numbers in compile errors pointing at the right line of this file.
        source += "#line " + std::to_string(lineNumber + 1) + "\n";
    }
}
}  // namespace

std::string ShaderProgram::loadSource(const std::string& path) {
    ZoneScoped;
    std::set<std::string> included;
    std::string source;
    appendSource(path, included, source);
    return source;
}

ShaderProgram::ShaderProgram(std::string vertexPath, std::string fragmentPath,
                             std::string tessControlPath, std::string tessEvaluationPath) {
    std::string vertexCode = loadSource(vertexPath);
    std::string fragmentCode = loadSource(fragmentPath);
    std::string tessControlCode = tessControlPath.empty() ? "" : loadSource(tessControlPath);
    std::string tessEvaluationCode =
        tessEvaluationPath.empty() ? "" : loadSource(tessEvaluationPath);
    const char* vShaderCode = vertexCode.c_str();
    const char* fShaderCode = fragmentCode.c_str();
    const char* tcShaderCode = tessControlCode.c_str();
    const char* teShaderCode = tessEvaluationCode.c_str();
    // 2. compile shaders
    unsigned int vertex, fragment, tessControl, tessEvaluation;
    // vertex shader
    vertex = glCreateShader(GL_VERTEX_SHADER);

    glShaderSource(vertex, 1, &vShaderCode, NULL);

    glCompileShader(vertex);
    checkCompileErrors(vertex, "VERTEX");
    // fragment ShaderProgram
    fragment = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragment, 1, &fShaderCode, NULL);
    glCompileShader(fragment);
    checkCompileErrors(fragment, "FRAGMENT");
    // if geometry shader is given, compile geometry shader
    if (tessControlPath != "") {
        tessControl = glCreateShader(GL_TESS_CONTROL_SHADER);
        glShaderSource(tessControl, 1, &tcShaderCode, NULL);
        glCompileShader(tessControl);
        checkCompileErrors(tessControl, "TESS_CONTROL");
    }

    if (tessEvaluationPath != "") {
        tessEvaluation = glCreateShader(GL_TESS_EVALUATION_SHADER);
        glShaderSource(tessEvaluation, 1, &teShaderCode, NULL);
        glCompileShader(tessEvaluation);
        checkCompileErrors(tessEvaluation, "TESS_EVALUATION");
    }
    // vertex and fragment shaders are already compiled above, no need to compile again
    // shader Program
    ID = glCreateProgram();
    glAttachShader(ID, vertex);
    glAttachShader(ID, fragment);
    if (tessControlPath != "") glAttachShader(ID, tessControl);
    if (tessEvaluationPath != "") glAttachShader(ID, tessEvaluation);
    glLinkProgram(ID);
    checkCompileErrors(ID, "PROGRAM");

    // delete the shaders as they're linked into our program now and no longer necessary
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    if (tessControlPath != "") glDeleteShader(tessControl);
    if (tessEvaluationPath != "") glDeleteShader(tessEvaluation);

    cacheActiveUniforms();  // Cache uniform locations after linking the program

    std::cout << "ShaderProgram created with ID: " << ID << std::endl;
}
// activate the shader
// ------------------------------------------------------------------------

void ShaderProgram::use() {
    glUseProgram(ID);
}
// utility uniform functions
// ------------------------------------------------------------------------
void ShaderProgram::setBool(const std::string& name, bool value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform1i(location, (int)value);
}
// ------------------------------------------------------------------------
void ShaderProgram::setInt(const std::string& name, int value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform1i(location, value);
}
// ------------------------------------------------------------------------
void ShaderProgram::setFloat(const std::string& name, float value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform1f(location, value);
}
// ------------------------------------------------------------------------
void ShaderProgram::setVec2(const std::string& name, const glm::vec2& value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform2fv(location, 1, &value[0]);
}
void ShaderProgram::setVec2(const std::string& name, float x, float y) {
    GLint location = getUniformLocation(name.c_str());
    glUniform2f(location, x, y);
}
// ------------------------------------------------------------------------
void ShaderProgram::setVec3(const std::string& name, const glm::vec3& value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform3fv(location, 1, &value[0]);
}
void ShaderProgram::setVec3(const std::string& name, float x, float y, float z) {
    GLint location = getUniformLocation(name.c_str());
    glUniform3f(location, x, y, z);
}
// ------------------------------------------------------------------------
void ShaderProgram::setVec4(const std::string& name, const glm::vec4& value) {
    GLint location = getUniformLocation(name.c_str());
    glUniform4fv(location, 1, &value[0]);
}
void ShaderProgram::setVec4(const std::string& name, float x, float y, float z, float w) {
    GLint location = getUniformLocation(name.c_str());
    glUniform4f(location, x, y, z, w);
}
// ------------------------------------------------------------------------
void ShaderProgram::setMat2(const std::string& name, const glm::mat2& mat) {
    GLint location = getUniformLocation(name.c_str());
    glUniformMatrix2fv(location, 1, GL_FALSE, &mat[0][0]);
}
// ------------------------------------------------------------------------
void ShaderProgram::setMat3(const std::string& name, const glm::mat3& mat) {
    GLint location = getUniformLocation(name.c_str());
    glUniformMatrix3fv(location, 1, GL_FALSE, &mat[0][0]);
}
// ------------------------------------------------------------------------
void ShaderProgram::setMat4(const std::string& name, const glm::mat4& mat) {
    GLint location = getUniformLocation(name.c_str());
    glUniformMatrix4fv(location, 1, GL_FALSE, &mat[0][0]);
}

// ------------------------------------------------------------------------
void ShaderProgram::setInt(const char* name, int value) {
    GLint location = getUniformLocation(name);
    glUniform1i(location, value);
}
void ShaderProgram::setFloat(const char* name, float value) {
    GLint location = getUniformLocation(name);
    glUniform1f(location, value);
}
void ShaderProgram::setVec2(const char* name, const glm::vec2& value) {
    GLint location = getUniformLocation(name);
    glUniform2fv(location, 1, &value[0]);
}
void ShaderProgram::setVec3(const char* name, const glm::vec3& value) {
    GLint location = getUniformLocation(name);
    glUniform3fv(location, 1, &value[0]);
}
void ShaderProgram::setVec4(const char* name, const glm::vec4& value) {
    GLint location = getUniformLocation(name);
    glUniform4fv(location, 1, &value[0]);
}
void ShaderProgram::setMat3(const char* name, const glm::mat3& mat) {
    GLint location = getUniformLocation(name);
    glUniformMatrix3fv(location, 1, GL_FALSE, &mat[0][0]);
}
void ShaderProgram::setMat4(const char* name, const glm::mat4& mat) {
    GLint location = getUniformLocation(name);
    glUniformMatrix4fv(location, 1, GL_FALSE, &mat[0][0]);
}

GLint ShaderProgram::getUniformLocation(const char* name) {
    // Check if the location is already cached
    auto it = uniformLocationCache.find(name);
    if (it != uniformLocationCache.end()) {
        return it->second;
    }

    // If not cached, query OpenGL for the location
    GLint location = glGetUniformLocation(ID, name);

    // Cache the location for future use
    uniformLocationCache[name] = location;
    return location;
}

void ShaderProgram::cacheActiveUniforms() {
    ZoneScoped;
    GLint numUniforms = 0;
    glGetProgramiv(ID, GL_ACTIVE_UNIFORMS, &numUniforms);

    for (GLint i = 0; i < numUniforms; i++) {
        char glName[256];
        GLsizei length;
        GLint size;
        GLenum type;
        glGetActiveUniform(ID, i, sizeof(glName), &length, &size, &type, glName);

        UniformName name = fromCString(glName);
        if (name != UniformName::Count) {
            uniformLocationCache[glName] = glGetUniformLocation(ID, glName);
        }
    }
}

void ShaderProgram::checkCompileErrors(GLuint shader, std::string type) {
    ZoneScoped;
    GLint success;
    GLchar infoLog[1024];
    if (type != "PROGRAM") {
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (!success) {
            glGetShaderInfoLog(shader, 1024, NULL, infoLog);
            std::cout << "ERROR::SHADER_COMPILATION_ERROR of type: " << type << "\n"
                      << infoLog << "\n -- --------------------------------------------------- -- "
                      << std::endl;
        }
    } else {
        glGetProgramiv(shader, GL_LINK_STATUS, &success);
        if (!success) {
            glGetProgramInfoLog(shader, 1024, NULL, infoLog);
            std::cout << "ERROR::PROGRAM_LINKING_ERROR of type: " << type << "\n"
                      << infoLog << "\n -- --------------------------------------------------- -- "
                      << std::endl;
        }
    }
}