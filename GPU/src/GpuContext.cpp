#include "smokegpu/GpuContext.h"

// glad must come before GLFW, so GLFW does not include the system OpenGL header.
#include <glad/glad.h>
#include <GLFW/glfw3.h>

namespace smoke::gpu {

namespace {

const char* glString(GLenum name) {
    const GLubyte* s = glGetString(name);
    return s ? reinterpret_cast<const char*>(s) : "?";
}

} // namespace

GpuContext::~GpuContext() {
    if (window_) glfwDestroyWindow(window_);
    if (glfwStarted_) glfwTerminate();
}

bool GpuContext::create(std::string& error) {
    if (!glfwInit()) {
        error = "glfwInit() failed";
        return false;
    }
    glfwStarted_ = true;

    // 4.6..4.3 have compute shaders; 4.1 is the macOS maximum and is tried only to report what exists.
    struct Version { int major, minor; };
    const Version versions[] = {{4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}};
    for (const Version& v : versions) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, v.major);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, v.minor);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        window_ = glfwCreateWindow(64, 64, "smoke_gpu", nullptr, nullptr);
        if (window_) break;
    }
    if (!window_) {
        error = "no OpenGL context (tried 4.6 down to 4.1)";
        return false;
    }

    glfwMakeContextCurrent(window_);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) {
        error = "gladLoadGLLoader() failed";
        return false;
    }

    glGetIntegerv(GL_MAJOR_VERSION, &info_.major);
    glGetIntegerv(GL_MINOR_VERSION, &info_.minor);
    info_.vendor   = glString(GL_VENDOR);
    info_.renderer = glString(GL_RENDERER);
    info_.version  = glString(GL_VERSION);
    // glad sets GLAD_GL_VERSION_4_3 only if the driver really offers 4.3, so the compute functions exist.
    info_.compute  = GLAD_GL_VERSION_4_3 != 0;
    return true;
}

} // namespace smoke::gpu
