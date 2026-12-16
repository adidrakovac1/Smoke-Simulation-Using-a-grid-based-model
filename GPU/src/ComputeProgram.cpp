#include "ComputeProgram.h"

#include <glad/glad.h>

#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

namespace smoke::gpu {

namespace {

bool readFile(const std::string& path, std::string& text) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

std::string shaderLog(GLuint shader) {
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
    glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
    return log.data();
}

std::string programLog(GLuint program) {
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
    glGetProgramInfoLog(program, static_cast<GLsizei>(log.size()), nullptr, log.data());
    return log.data();
}

} // namespace

ComputeProgram::~ComputeProgram() {
    if (program_) glDeleteProgram(program_);
}

ComputeProgram::ComputeProgram(ComputeProgram&& other) noexcept : program_(std::exchange(other.program_, 0u)) {}

ComputeProgram& ComputeProgram::operator=(ComputeProgram&& other) noexcept {
    if (this != &other) {
        if (program_) glDeleteProgram(program_);
        program_ = std::exchange(other.program_, 0u);
    }
    return *this;
}

bool ComputeProgram::load(const std::string& fileName, std::string& error) {
    const std::string path = std::string(SMOKE_GPU_SHADER_DIR) + "/" + fileName;
    std::string source;
    if (!readFile(path, source)) {
        error = "cannot read " + path;
        return false;
    }

    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    const char* text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        error = fileName + ": compile error\n" + shaderLog(shader);
        glDeleteShader(shader);
        return false;
    }

    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);  // stays alive while attached; freed together with the program
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        error = fileName + ": link error\n" + programLog(program);
        glDeleteProgram(program);
        return false;
    }

    if (program_) glDeleteProgram(program_);
    program_ = program;
    return true;
}

void ComputeProgram::use() const { glUseProgram(program_); }

void ComputeProgram::dispatch1D(unsigned count, unsigned groupSize) {
    glDispatchCompute((count + groupSize - 1) / groupSize, 1, 1);
}

} // namespace smoke::gpu
