#include "ofApp.h"
#include "ofMain.h"

// Entry point for the bioluminescent water application
int main() {

    // Configure window settings object
    ofGLFWWindowSettings s;

    // Request OpenGL 3.2 context so GLSL 150 shaders work
    s.setGLVersion(3, 2);

    // Set initial window size before settings file is applied
    s.setSize(1280, 800);

    // Allow user to resize the window
    s.resizable = true;

    // Use a normal decorated window with frame and title bar
    s.decorated = true;

    // Disable MSAA since offscreen FBOs do not use multisampling
    s.numSamples = 0;

    // Disable default depth buffer because we render into custom FBOs
    s.depthBits = 0;

    // No stencil buffer needed for this project
    s.stencilBits = 0;

    // Enable double buffering for smoother frame updates
    s.doubleBuffering = true;

    // Set title that appears in the window bar
    s.title = "Bioluminescent Water";

    // Create window using the configured settings
    auto window = ofCreateWindow(s);

    // Attach the main app instance to this window
    ofRunApp(window, std::make_shared<ofApp>());

    // Start the main openFrameworks loop
    ofRunMainLoop();
}
