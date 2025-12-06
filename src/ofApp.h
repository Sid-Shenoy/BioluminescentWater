#pragma once
#include "GlowField.h"
#include "PostFX.h"
#include "WaterSim.h"
#include "ofMain.h"
#include "ofxGui.h"

// Main app that runs water, glow and post effects
// Handles input, settings, GUI and drawing

class ofApp : public ofBaseApp {
public:
    // Core lifecycle
    void setup() override; // load settings and allocate modules
    void update() override; // step sim, update glow, build HDR and bloom
    void draw() override; // draw final image and GUI
    ~ofApp() override;

    // Input handling
    void keyPressed(int key) override;
    void mouseDragged(int x, int y, int button) override;
    void mousePressed(int x, int y, int button) override;
    void mouseReleased(int x, int y, int button) override;

    // Window resize callback
    void windowResized(int w, int h) override;
    // Resize order to keep buffers in sync and avoid a flash:
    // 1) post.resize(viewSize)
    // 2) sim.resize(simSize)
    // 3) glow.resize(simSize)
    // 4) glow.setPrevHeight(sim.height())

private:
    // Load settings from JSON and apply hotkeys
    void loadSettings(const std::string & path);
    void applyHotkeys(int key);

    // Clamp frame delta time to avoid huge jumps
    float clampFrameDt(float rawDt) const;

    // Reload all relevant shaders
    void reloadAllShaders();

    // Allocate or resize modules and push parameters
    void applySettings();

    // GUI setup and sync
    void setupGui();
    void syncParamsFromGui();
    void onClearAll();
    void onResetParams();

    // Main GUI panel
    ofxPanel gui;
    ofParameterGroup pgToggles, pgSim, pgGlow, pgPost, pgBrush, pgColors;

    // Toggle flags for glow, bloom and brush velocity
    ofParameter<bool> p_glowEnabled, p_enableBloom, p_affectVelocity;

    // Water simulation params
    ofParameter<float> p_waveSpeed, p_viscosity, p_globalDamping, p_edgeDamping, p_normalScale;
    ofParameter<int> p_edgeWidth;

    // Glow field params
    ofParameter<float> p_threshold, p_halfLife, p_dtClamp, p_spreadStrength, p_spreadRadiusTexels, p_clampMax;

    // Post processing params (exposure and bloom)
    ofParameter<float> p_exposure, p_whitePoint, p_bloomThreshold, p_bloomSigma;
    ofParameter<int> p_bloomIters;

    // Brush radius and strength for mouse impulses
    ofParameter<float> p_brushRadius, p_brushStrength;

    // Base water color sliders
    ofParameter<float> p_baseWaterR, p_baseWaterG, p_baseWaterB;

    // Glow color sliders
    ofParameter<float> p_glowR, p_glowG, p_glowB;

    // Buttons at bottom of the panel
    ofxButton btnClearAll;
    ofxButton btnResetParams;

    // Debug visualization mode for drawing (final, height, velocity, glow, normals)
    enum class DebugView {
        Final = 0,
        Height = 1,
        Velocity = 2,
        Glow = 3,
        Normals = 4
    };

    DebugView debugView_ = DebugView::Final;
};
