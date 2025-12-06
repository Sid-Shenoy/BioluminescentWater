#pragma once

#include "ofMain.h"
#include <functional>
#include <string>
#include <vector>

// Small GPU helpers for shaders and fullscreen passes
namespace gfx {

// Load fragment shader and build a fullscreen shader program
inline ofShader loadShader(
    const std::string & fragPath,
    const std::vector<std::string> & defines = {},
    const std::vector<std::pair<std::string, int>> & fragOutBindings = {}) {

    // Read fragment source from file
    ofBuffer buf = ofBufferFromFile(fragPath);
    std::string fragSrc = buf.getText();
    if (fragSrc.empty()) {
        ofLogError("gfx::loadShader") << "Shader file empty or not found: " << fragPath;
    }

    // Make sure there is a GLSL version line, default to 150
    if (fragSrc.find("#version") == std::string::npos) {
        fragSrc = std::string("#version 150\n") + fragSrc;
    }

    // Insert optional #defines right after the version line
    if (!defines.empty()) {
        size_t verPos = fragSrc.find("#version");
        size_t lineEnd = (verPos == std::string::npos) ? 0 : fragSrc.find('\n', verPos);
        if (lineEnd == std::string::npos) lineEnd = fragSrc.size();
        std::string header;
        for (const auto & d : defines)
            header += "#define " + d + "\n";
        fragSrc.insert(lineEnd + 1, header);
    }

    // Minimal fullscreen vertex shader using oF attributes
    static const char * kFullscreenVS = R"(
        #version 150
        uniform mat4 modelViewProjectionMatrix;
        in vec4 position;
        in vec2 texcoord;

        out vec2 vTex;

        void main() {
            gl_Position = modelViewProjectionMatrix * position;
            vTex = texcoord;  // use provided texcoords
        }
    )";

    ofShader sh;

    // Compile vertex and fragment stages from source
    bool okVS = sh.setupShaderFromSource(GL_VERTEX_SHADER, kFullscreenVS);
    bool okFS = sh.setupShaderFromSource(GL_FRAGMENT_SHADER, fragSrc);
    if (!okVS || !okFS) {
        ofLogError("gfx::loadShader") << "  setupShaderFromSource failed for: " << fragPath;
    }

    // Use default oF attribute bindings (position, texcoord, etc.)
    sh.bindDefaults();

    // Bind fragment outputs for MRT before linking if requested
    GLuint prog = sh.getProgram();
    for (const auto & p : fragOutBindings) {
        glBindFragDataLocation(prog, p.second, p.first.c_str());
    }

    // Link program and log result
    sh.linkProgram();
    if (!sh.isLoaded()) {
        ofLogError("gfx::loadShader") << "  FAILURE: could not link " << fragPath
                                      << " (check console for GLSL errors)";
    }
    return sh;
}

// Log the current OpenGL error code, if any
inline void logGlError(const char * where) {
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        ofLogError("GL") << where << " glGetError=" << (int)err;
    }
}

// Check that a list of uniforms exists in the given shader program
inline void logUniformsExist(const ofShader & sh, const std::string & tag,
    const std::vector<const char *> & names) {
    GLuint prog = const_cast<ofShader &>(sh).getProgram();
    for (auto n : names) {
        GLint loc = glGetUniformLocation(prog, n);
        if (loc < 0) {
            ofLogWarning(tag) << "  MISSING uniform: " << n;
        }
    }
}

// Copy texture content into an FBO with a fullscreen draw
inline void blit(const ofTexture & src, ofFbo & dst) {
    dst.begin();
    ofClear(0, 0, 0, 0); // clear to transparent
    src.draw(0, 0, dst.getWidth(), dst.getHeight()); // stretch to FBO size
    dst.end();
}

// Render a fullscreen pass into an FBO using a draw callback
inline void drawFullscreen(ofFbo & target, std::function<void()> drawBody) {
    logGlError("gfx::drawFullscreen (pre-begin)");

    ofPushView();
    ofPushStyle();

    // Force overwrite in the target, style stack will restore state
    ofDisableAlphaBlending();

    target.begin();

    const int w = static_cast<int>(target.getWidth());
    const int h = static_cast<int>(target.getHeight());

    // Set viewport and orthographic projection to match the FBO
    ofViewport(0, 0, w, h);
    ofSetupScreenOrtho(w, h, -1, 1); // origin at top left

    // User provided draw code (sets shader, clears, draws quad, etc.)
    drawBody();

    target.end();

    ofPopStyle();
    ofPopView();

    logGlError("gfx::drawFullscreen (post-end)");
}

} // namespace gfx
