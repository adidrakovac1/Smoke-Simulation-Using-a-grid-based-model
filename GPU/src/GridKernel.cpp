#include "GridKernel.h"

#include <glad/glad.h>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace smoke::gpu {

namespace {

// Must match local_size_x/y/z in wrap_compute.glsl. TODO(measure): best work group size (G5).
constexpr int kGroupSize = 4;

bool readShaderFile(const std::string& fileName, std::string& text, std::string& error) {
    const std::string path = std::string(SMOKE_GPU_SHADER_DIR) + "/" + fileName;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot read " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

// Replaces every line  #include "file"  by that file, with #line directives so that compiler messages stay useful.
bool expandIncludes(const std::string& text, std::string& out, std::string& error) {
    std::istringstream in(text);
    std::string        line, included;
    int                number = 0, fileIndex = 2;
    out = "#line 1 1\n";
    while (std::getline(in, line)) {
        ++number;
        const std::string key = "#include \"";
        if (line.compare(0, key.size(), key) != 0) {
            out += line + "\n";
            continue;
        }
        const std::string name = line.substr(key.size(), line.find('"', key.size()) - key.size());
        if (!readShaderFile(name, included, error)) return false;
        out += "#line 1 " + std::to_string(fileIndex++) + "\n" + included + "\n#line " + std::to_string(number + 1) + " 1\n";
    }
    return true;
}

struct ImageFormat {
    GLenum      gl;
    const char* glsl;
};

ImageFormat imageFormatOf(CellFormat f) {
    if (f == CellFormat::RGBA) return {GL_RGBA32F, "rgba32f"};
    if (f == CellFormat::HalfR) return {GL_R16F, "r16f"};
    if (f == CellFormat::HalfRGBA) return {GL_RGBA16F, "rgba16f"};
    if (f == CellFormat::RG) return {GL_RG32F, "rg32f"};
    return {GL_R32F, "r32f"};
}

bool attachShader(GLuint program, GLenum type, const std::string& source, const std::string& name,
                  std::string& error) {
    const GLuint shader = glCreateShader(type);
    const char*  text   = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE) {
        glAttachShader(program, shader);
    } else {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
        glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
        error = name + ": compile error\n" + log.data();
    }
    glDeleteShader(shader);  // stays alive while attached; freed together with the program
    return ok == GL_TRUE;
}

bool linkProgram(GLuint program, const std::string& name, std::string& error) {
    glLinkProgram(program);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok == GL_TRUE) return true;
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    std::vector<char> log(static_cast<std::size_t>(length > 1 ? length : 1));
    glGetProgramInfoLog(program, static_cast<GLsizei>(log.size()), nullptr, log.data());
    error = name + ": link error\n" + log.data();
    return false;
}

} // namespace

bool pathSupported(GpuPath path) {
    return path == GpuPath::Compute ? GLAD_GL_VERSION_4_3 != 0 : GLAD_GL_VERSION_4_1 != 0;
}

GpuPath bestPath() { return pathSupported(GpuPath::Compute) ? GpuPath::Compute : GpuPath::Fragment; }

GridKernel::~GridKernel() { release(); }

void GridKernel::release() {
    if (program_) glDeleteProgram(program_);
    if (vertexArray_) glDeleteVertexArrays(1, &vertexArray_);
    program_ = vertexArray_ = 0;
}

bool GridKernel::load(const std::string& fileName, GpuPath path, CellFormat output, std::string& error, const char* define) {
    if (!pathSupported(path)) {
        error = std::string("this OpenGL context cannot run the ") + pathName(path) + " path";
        return false;
    }
    const bool compute = path == GpuPath::Compute;
    std::string wrapper, formula, expanded, vertex, geometry;
    if (!readShaderFile(compute ? "wrap_compute.glsl" : "wrap_fragment.glsl", wrapper, error) ||
        !readShaderFile(fileName, formula, error) || !expandIncludes(formula, expanded, error))
        return false;
    if (compute) {
        const std::string marker = "layout(OUTPUT_FORMAT";
        const std::size_t at     = wrapper.find(marker);
        if (at == std::string::npos) {
            error = "wrap_compute.glsl: no OUTPUT_FORMAT";
            return false;
        }
        wrapper.replace(at, marker.size(), std::string("layout(") + imageFormatOf(output).glsl);
    }
    if (!compute && (!readShaderFile("layers.vert", vertex, error) || !readShaderFile("layers.geom", geometry, error)))
        return false;

    const std::string variant = define ? std::string("#define ") + define + "\n" : "";
    const std::string source  = wrapper + "\n" + variant + expanded;
    const GLuint      program = glCreateProgram();
    const bool ok = compute ? attachShader(program, GL_COMPUTE_SHADER, source, fileName, error)
                            : attachShader(program, GL_VERTEX_SHADER, vertex, "layers.vert", error) &&
                                  attachShader(program, GL_GEOMETRY_SHADER, geometry, "layers.geom", error) &&
                                  attachShader(program, GL_FRAGMENT_SHADER, source, fileName, error);
    if (!ok || !linkProgram(program, fileName, error)) {
        glDeleteProgram(program);
        return false;
    }

    release();
    path_    = path;
    output_  = output;
    program_ = program;
    if (!compute) glGenVertexArrays(1, &vertexArray_);
    boxOrigin_ = uniform("boxOrigin");
    boxSize_   = compute ? uniform("boxSize") : -1;
    gridSize_  = glGetUniformLocation(program_, "gridSize");
    return true;
}

void GridKernel::use() const { glUseProgram(program_); }

int GridKernel::uniform(const char* name) const {
    const GLint location = glGetUniformLocation(program_, name);
    if (location < 0) throw std::runtime_error(std::string("GridKernel: no active uniform '") + name + "'");
    return location;
}

void GridKernel::set(const char* name, float value) const { glUniform1f(uniform(name), value); }
void GridKernel::set(const char* name, int value) const { glUniform1i(uniform(name), value); }
void GridKernel::setUnsigned(const char* name, unsigned value) const { glUniform1ui(uniform(name), value); }
void GridKernel::set3(const char* name, const float value[3]) const { glUniform3fv(uniform(name), 1, value); }
void GridKernel::set4Array(const char* name, int count, const float* values) const {
    if (count > 0) glUniform4fv(uniform(name), count, values);
}

void GridKernel::setInput(const char* name, int unit, const FieldTexture& field) const {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(GL_TEXTURE_3D, field.id());
    glUniform1i(uniform(name), unit);
    glActiveTexture(GL_TEXTURE0);
}

void GridKernel::run(const FieldTexture& output, const CellBox& box, const GridSize* grid) const {
    if (box.nx <= 0 || box.ny <= 0 || box.nz <= 0) return;
    if (output.format() != output_) throw std::invalid_argument("GridKernel::run: output has another format");
    glUniform3i(boxOrigin_, box.x, box.y, box.z);
    const GridSize g = grid ? *grid : GridSize{output.sizeX() - 2, output.sizeY() - 2, output.sizeZ() - 2};
    if (gridSize_ >= 0) glUniform3i(gridSize_, g.nx, g.ny, g.nz);

    if (path_ == GpuPath::Compute) {
        glUniform3i(boxSize_, box.nx, box.ny, box.nz);
        glBindImageTexture(0, output.id(), 0, GL_TRUE, 0, GL_WRITE_ONLY, imageFormatOf(output_).gl);
        const auto groups = [](int n) { return static_cast<GLuint>((n + kGroupSize - 1) / kGroupSize); };
        glDispatchCompute(groups(box.nx), groups(box.ny), groups(box.nz));
        // Everything written here is visible to: later texelFetch, imageStore, upload/download, clear and drawing.
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                        GL_TEXTURE_UPDATE_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT);
        return;
    }

    // One pixel = one cell: the viewport covers a whole layer, the scissor keeps only the cells of the box.
    glBindFramebuffer(GL_FRAMEBUFFER, output.framebuffer());
    glViewport(0, 0, output.sizeX(), output.sizeY());
    glEnable(GL_SCISSOR_TEST);
    glScissor(box.x, box.y, box.nx, box.ny);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindVertexArray(vertexArray_);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 3, box.nz);  // one triangle per z layer
    glBindVertexArray(0);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

} // namespace smoke::gpu
