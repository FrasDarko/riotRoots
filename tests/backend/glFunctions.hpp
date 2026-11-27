/// @file
/// @brief Context-local, checked SDL loader for the small subset of core OpenGL used by the probe.
#pragma once
#define GL_GLEXT_PROTOTYPES
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <stdexcept>
#include <string>
namespace evaluation {
/// @brief Resolve after making the owning core context current. Every entry is required by 3.3.
struct GlFunctions {
private:
    template <class Function> static Function resolve(const char* name) {
        const auto address = SDL_GL_GetProcAddress(name);
        if (!address) {
            throw std::runtime_error(std::string("Missing core entry point ") + name);
        }
        return reinterpret_cast<Function>(address);
    }

public:
    decltype(&glGetString) getString = resolve<decltype(&glGetString)>("glGetString");
    decltype(&glGetIntegerv) getIntegerv = resolve<decltype(&glGetIntegerv)>("glGetIntegerv");
    decltype(&glGetError) getError = resolve<decltype(&glGetError)>("glGetError");
    decltype(&glCreateShader) createShader = resolve<decltype(&glCreateShader)>("glCreateShader");
    decltype(&glShaderSource) shaderSource = resolve<decltype(&glShaderSource)>("glShaderSource");
    decltype(&glCompileShader) compileShader = resolve<decltype(&glCompileShader)>("glCompileShader");
    decltype(&glGetShaderiv) getShaderiv = resolve<decltype(&glGetShaderiv)>("glGetShaderiv");
    decltype(&glGetShaderInfoLog) getShaderInfoLog =
        resolve<decltype(&glGetShaderInfoLog)>("glGetShaderInfoLog");
    decltype(&glDeleteShader) deleteShader = resolve<decltype(&glDeleteShader)>("glDeleteShader");
    decltype(&glCreateProgram) createProgram = resolve<decltype(&glCreateProgram)>("glCreateProgram");
    decltype(&glAttachShader) attachShader = resolve<decltype(&glAttachShader)>("glAttachShader");
    decltype(&glLinkProgram) linkProgram = resolve<decltype(&glLinkProgram)>("glLinkProgram");
    decltype(&glGetProgramiv) getProgramiv = resolve<decltype(&glGetProgramiv)>("glGetProgramiv");
    decltype(&glGetProgramInfoLog) getProgramInfoLog =
        resolve<decltype(&glGetProgramInfoLog)>("glGetProgramInfoLog");
    decltype(&glUseProgram) useProgram = resolve<decltype(&glUseProgram)>("glUseProgram");
    decltype(&glGetUniformLocation) getUniformLocation =
        resolve<decltype(&glGetUniformLocation)>("glGetUniformLocation");
    decltype(&glUniform1i) uniform1i = resolve<decltype(&glUniform1i)>("glUniform1i");
    decltype(&glUniform4fv) uniform4fv = resolve<decltype(&glUniform4fv)>("glUniform4fv");
    decltype(&glGenTextures) genTextures = resolve<decltype(&glGenTextures)>("glGenTextures");
    decltype(&glActiveTexture) activeTexture = resolve<decltype(&glActiveTexture)>("glActiveTexture");
    decltype(&glBindTexture) bindTexture = resolve<decltype(&glBindTexture)>("glBindTexture");
    decltype(&glTexParameteri) texParameteri = resolve<decltype(&glTexParameteri)>("glTexParameteri");
    decltype(&glTexImage2D) texImage2D = resolve<decltype(&glTexImage2D)>("glTexImage2D");
    decltype(&glGenerateMipmap) generateMipmap = resolve<decltype(&glGenerateMipmap)>("glGenerateMipmap");
    decltype(&glGenBuffers) genBuffers = resolve<decltype(&glGenBuffers)>("glGenBuffers");
    decltype(&glBindBuffer) bindBuffer = resolve<decltype(&glBindBuffer)>("glBindBuffer");
    decltype(&glBufferData) bufferData = resolve<decltype(&glBufferData)>("glBufferData");
    decltype(&glGenVertexArrays) genVertexArrays = resolve<decltype(&glGenVertexArrays)>("glGenVertexArrays");
    decltype(&glBindVertexArray) bindVertexArray = resolve<decltype(&glBindVertexArray)>("glBindVertexArray");
    decltype(&glEnableVertexAttribArray) enableVertexAttribArray =
        resolve<decltype(&glEnableVertexAttribArray)>("glEnableVertexAttribArray");
    decltype(&glVertexAttribPointer) vertexAttribPointer =
        resolve<decltype(&glVertexAttribPointer)>("glVertexAttribPointer");
    decltype(&glGenFramebuffers) genFramebuffers = resolve<decltype(&glGenFramebuffers)>("glGenFramebuffers");
    decltype(&glBindFramebuffer) bindFramebuffer = resolve<decltype(&glBindFramebuffer)>("glBindFramebuffer");
    decltype(&glFramebufferTexture2D) framebufferTexture2D =
        resolve<decltype(&glFramebufferTexture2D)>("glFramebufferTexture2D");
    decltype(&glCheckFramebufferStatus) checkFramebufferStatus =
        resolve<decltype(&glCheckFramebufferStatus)>("glCheckFramebufferStatus");
    decltype(&glGenRenderbuffers) genRenderbuffers =
        resolve<decltype(&glGenRenderbuffers)>("glGenRenderbuffers");
    decltype(&glBindRenderbuffer) bindRenderbuffer =
        resolve<decltype(&glBindRenderbuffer)>("glBindRenderbuffer");
    decltype(&glRenderbufferStorage) renderbufferStorage =
        resolve<decltype(&glRenderbufferStorage)>("glRenderbufferStorage");
    decltype(&glFramebufferRenderbuffer) framebufferRenderbuffer =
        resolve<decltype(&glFramebufferRenderbuffer)>("glFramebufferRenderbuffer");
    decltype(&glViewport) viewport = resolve<decltype(&glViewport)>("glViewport");
    decltype(&glDisable) disable = resolve<decltype(&glDisable)>("glDisable");
    decltype(&glEnable) enable = resolve<decltype(&glEnable)>("glEnable");
    decltype(&glBlendFuncSeparate) blendFuncSeparate =
        resolve<decltype(&glBlendFuncSeparate)>("glBlendFuncSeparate");
    decltype(&glColorMask) colorMask = resolve<decltype(&glColorMask)>("glColorMask");
    decltype(&glClearColor) clearColor = resolve<decltype(&glClearColor)>("glClearColor");
    decltype(&glClearStencil) clearStencil = resolve<decltype(&glClearStencil)>("glClearStencil");
    decltype(&glClear) clear = resolve<decltype(&glClear)>("glClear");
    decltype(&glStencilMask) stencilMask = resolve<decltype(&glStencilMask)>("glStencilMask");
    decltype(&glStencilFunc) stencilFunc = resolve<decltype(&glStencilFunc)>("glStencilFunc");
    decltype(&glStencilOp) stencilOp = resolve<decltype(&glStencilOp)>("glStencilOp");
    decltype(&glDrawArrays) drawArrays = resolve<decltype(&glDrawArrays)>("glDrawArrays");
    decltype(&glFinish) finish = resolve<decltype(&glFinish)>("glFinish");
    decltype(&glFlush) flush = resolve<decltype(&glFlush)>("glFlush");
    decltype(&glGenQueries) genQueries = resolve<decltype(&glGenQueries)>("glGenQueries");
    decltype(&glBeginQuery) beginQuery = resolve<decltype(&glBeginQuery)>("glBeginQuery");
    decltype(&glEndQuery) endQuery = resolve<decltype(&glEndQuery)>("glEndQuery");
    decltype(&glGetQueryiv) getQueryiv = resolve<decltype(&glGetQueryiv)>("glGetQueryiv");
    decltype(&glGetQueryObjectui64v) getQueryObjectui64v =
        resolve<decltype(&glGetQueryObjectui64v)>("glGetQueryObjectui64v");
    decltype(&glReadPixels) readPixels = resolve<decltype(&glReadPixels)>("glReadPixels");
};
} // namespace evaluation
