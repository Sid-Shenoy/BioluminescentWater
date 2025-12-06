#include "ofApp.h"
#include "Utils.h"
#include <algorithm>
#include <string>

// Local app state (kept in this file instead of ofApp class)
namespace {

struct BrushSettings {
    // Radius of brush in normalized screen space
    float radius = 0.05f;
    // Height change applied when clicking
    float strength = 0.6f;
    // Also modify velocity when true
    bool affectVelocity = true;
};

// Settings that link window, sim, glow and post
struct AppSettings {
    // View size in pixels
    glm::ivec2 viewSize { 1280, 800 };
    // Simulation grid size in pixels
    glm::ivec2 simSize { 512, 512 };
    // Maximum frame delta we will accept
    float frameMaxDt = 0.050f;

    // Parameters for each module
    WaterParams water;
    GlowParams glow;
    PostParams post;

    // Mouse brush settings for impulses
    BrushSettings brush;
};

// Active settings used while the app runs
static AppSettings g;
// Copy of initial settings so we can reset later
static AppSettings gInit;

// Global instances for simulation, glow and post
static WaterSim gSim;
static GlowField gGlow;
static PostFX gPost;

// Brush stroke history to interpolate impulses when dragging quickly
static glm::vec2 gLastBrushPos(0.0f);
static bool gHasLastBrushPos = false;

// Convert a JSON array to ivec2, fall back to default if invalid
static glm::ivec2 toIVec2(const ofJson & j, const glm::ivec2 & def) {
    if (!j.is_array() || j.size() < 2) return def;
    return { j[0].get<int>(), j[1].get<int>() };
}

// Convert a JSON array to vec3 with a default value
static glm::vec3 toVec3(const ofJson & j, const glm::vec3 & def) {
    if (!j.is_array() || j.size() < 3) return def;
    return { j[0].get<float>(), j[1].get<float>(), j[2].get<float>() };
}

// Load water parameters from JSON into global settings
static void loadWaterParams(const ofJson & jw) {
    // Start from current values so missing fields stay the same
    WaterParams p = g.water;
    if (jw.contains("waveSpeed")) p.waveSpeed = jw["waveSpeed"].get<float>();
    if (jw.contains("viscosity")) p.viscosity = jw["viscosity"].get<float>();
    if (jw.contains("globalDamping")) p.globalDamping = jw["globalDamping"].get<float>();
    if (jw.contains("normalScale")) p.normalScale = jw["normalScale"].get<float>();
    if (jw.contains("cflSafety")) p.cflSafety = jw["cflSafety"].get<float>();
    if (jw.contains("edgeDamping")) p.edgeDamping = jw["edgeDamping"].get<float>();
    if (jw.contains("edgeWidth")) p.edgeWidth = jw["edgeWidth"].get<int>();
    if (jw.contains("useVelocityMipsForCFL")) p.useVelocityMipsForCFL = jw["useVelocityMipsForCFL"].get<bool>();
    if (jw.contains("maxSubstepDt")) p.maxSubstepDt = jw["maxSubstepDt"].get<float>();
    if (jw.contains("maxSubsteps")) p.maxSubsteps = jw["maxSubsteps"].get<int>();
    g.water = p;
}

// Load glow parameters from JSON into global settings
static void loadGlowParams(const ofJson & jg) {
    GlowParams p = g.glow;
    if (jg.contains("enabled")) p.enabled = jg["enabled"].get<bool>();
    if (jg.contains("threshold")) p.threshold = jg["threshold"].get<float>();
    if (jg.contains("halfLife")) p.halfLife = jg["halfLife"].get<float>();
    if (jg.contains("dtClamp")) p.dtClamp = jg["dtClamp"].get<float>();
    if (jg.contains("spreadStrength")) p.spreadStrength = jg["spreadStrength"].get<float>();
    if (jg.contains("spreadRadiusTexels")) p.spreadRadiusTexels = jg["spreadRadiusTexels"].get<float>();
    if (jg.contains("clampMax")) p.clampMax = jg["clampMax"].get<float>();

    // Decode which glow metric to use by name
    if (jg.contains("metric")) {
        const std::string m = jg["metric"].get<std::string>();
        if (m == "HeightTimeDerivative")
            p.metric = GlowActivationMetric::HeightTimeDerivative;
        else if (m == "HeightGradient" || m == "GradientMagnitude")
            p.metric = GlowActivationMetric::HeightGradient;
        else if (m == "KineticEnergy" || m == "VelocityMagnitude")
            p.metric = GlowActivationMetric::KineticEnergy;
        else
            p.metric = GlowActivationMetric::Combined;
    }

    // Optional weights for combined mode
    if (jg.contains("metricWeights")) {
        const auto & w = jg["metricWeights"];
        p.metricWeights = toVec3(w, p.metricWeights);
    }
    // Per channel scale for raw metrics
    if (jg.contains("metricScale")) {
        const auto & s = jg["metricScale"];
        p.metricScale = toVec3(s, p.metricScale);
    }
    g.glow = p;
}

// Load post processing parameters from JSON into global settings
static void loadPostParams(const ofJson & jp) {
    PostParams p = g.post;
    if (jp.contains("exposure")) p.exposure = jp["exposure"].get<float>();
    if (jp.contains("whitePoint")) p.whitePoint = jp["whitePoint"].get<float>();
    if (jp.contains("baseWaterColor")) p.baseWaterColor = toVec3(jp["baseWaterColor"], p.baseWaterColor);
    if (jp.contains("lightDirection")) p.lightDirection = toVec3(jp["lightDirection"], p.lightDirection);
    if (jp.contains("specular")) p.specular = jp["specular"].get<float>();
    if (jp.contains("shininess")) p.shininess = jp["shininess"].get<float>();
    if (jp.contains("reflectionStrength")) p.reflectionStrength = jp["reflectionStrength"].get<float>();
    if (jp.contains("glowColor")) p.glowColor = toVec3(jp["glowColor"], p.glowColor);
    if (jp.contains("enableBloom")) p.enableBloom = jp["enableBloom"].get<bool>();
    if (jp.contains("bloomThreshold")) p.bloomThreshold = jp["bloomThreshold"].get<float>();
    if (jp.contains("bloomSigma")) p.bloomSigma = jp["bloomSigma"].get<float>();
    if (jp.contains("bloomIters")) p.bloomIters = jp["bloomIters"].get<int>();
    if (jp.contains("bloomDownscale")) p.bloomDownscale = jp["bloomDownscale"].get<int>();
    g.post = p;
}

// Load brush settings from JSON into global settings
static void loadBrush(const ofJson & jb) {
    if (jb.contains("radius")) g.brush.radius = jb["radius"].get<float>();
    if (jb.contains("strength")) g.brush.strength = jb["strength"].get<float>();
    if (jb.contains("affectVelocity")) g.brush.affectVelocity = jb["affectVelocity"].get<bool>();
}

// Convert mouse coordinates in pixels to [0,1] space
static glm::vec2 mouseTo01(int x, int y) {
    const glm::vec2 vs = glm::vec2(g.viewSize);
    if (vs.x <= 0 || vs.y <= 0) return glm::vec2(0.0f);

    // X is standard, Y is flipped because screen origin differs from GLSL
    const float u = static_cast<float>(x) / vs.x;
    const float v = 1.0f - (static_cast<float>(y) / vs.y);
    return glm::clamp(glm::vec2(u, v), glm::vec2(0.0f), glm::vec2(1.0f));
}

} // anonymous namespace

// Setup main application state and GUI
void ofApp::setup() {
    // Sync drawing to display to avoid tearing
    ofSetVerticalSync(true);
    // Use normalized texture coordinates in shaders
    ofDisableArbTex();

    // Load settings from JSON and allocate modules
    loadSettings("settings.json");

    // Build GUI controls
    setupGui();
}

// Cleanup listeners on destroy
ofApp::~ofApp() {
    btnClearAll.removeListener(this, &ofApp::onClearAll);
    btnResetParams.removeListener(this, &ofApp::onResetParams);
}

// Main per frame update
void ofApp::update() {
    // Read delta time from openFrameworks
    const float rawDt = ofGetLastFrameTime();
    const float dt = clampFrameDt(rawDt);

    // Sync GUI sliders and toggles into global params
    syncParamsFromGui();

    // Step shallow water simulation
    gSim.step(dt);

    // Update glow field using height and velocity
    gGlow.update(gSim.height(), &gSim.velocity(), dt);

    // Rebuild HDR buffer and then run bloom
    gPost.buildHDR(gSim.height(), gSim.normals(), gGlow.emissionTex());
    gPost.computeBloom();
}

// Draw final image and GUI
void ofApp::draw() {

    // Clear background to black
    ofBackground(0);

    // Choose what to visualize based on debugView_
    const float w = static_cast<float>(ofGetWidth());
    const float h = static_cast<float>(ofGetHeight());

    switch (debugView_) {
    case DebugView::Height:
        // Show height field as grayscale
        gSim.height().draw(0, h, w, -h);
        break;
    case DebugView::Velocity:
        // Show velocity field (RG encoded)
        gSim.velocity().draw(0, h, w, -h);
        break;
    case DebugView::Glow:
        // Show glow emission buffer
        gGlow.emissionTex().draw(0, h, w, -h);
        break;
    case DebugView::Normals:
        // Show surface normals as RGB
        gSim.normals().draw(0, h, w, -h);
        break;
    case DebugView::Final:
    default:
        // Draw tonemapped result to the window
        gPost.drawToScreen();
        break;
    }

    // Position GUI in the top right corner
    gui.setPosition(ofGetWidth() - gui.getWidth() - 12, 12);
    gui.draw();
}

// Route key presses to small helper for hotkeys
void ofApp::keyPressed(int key) {
    applyHotkeys(key);
}

// Handle mouse presses to add impulses
void ofApp::mousePressed(int x, int y, int button) {
    if (button != OF_MOUSE_BUTTON_LEFT) return;

    // Convert to normalized coordinates for shaders
    const glm::vec2 p01 = mouseTo01(x, y);

    // Start a new stroke and add the initial impulse
    gLastBrushPos = p01;
    gHasLastBrushPos = true;
    gSim.addImpulse(p01, g.brush.radius, g.brush.strength, g.brush.affectVelocity);
}

// Handle mouse drag to paint continuous impulses
void ofApp::mouseDragged(int x, int y, int button) {
    if (button != OF_MOUSE_BUTTON_LEFT) return;

    // Reuse same mapping and logging as mousePressed
    const glm::vec2 p01 = mouseTo01(x, y);

    // If we don't have a previous point, fall back to a single impulse
    if (!gHasLastBrushPos) {
        gLastBrushPos = p01;
        gHasLastBrushPos = true;
        gSim.addImpulse(p01, g.brush.radius, g.brush.strength, g.brush.affectVelocity);
        return;
    }

    // Interpolate impulses between last and current mouse position
    const glm::vec2 prev = gLastBrushPos;
    const glm::vec2 curr = p01;
    const float dist = glm::length(curr - prev);

    const float spacing = std::max(0.5f * g.brush.radius, 0.001f);
    int steps = (spacing > 0.0f)
        ? std::max(1, static_cast<int>(std::ceil(dist / spacing)))
        : 1;

    // Add impulses along the path of the stroke
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        glm::vec2 p = glm::mix(prev, curr, t);
        gSim.addImpulse(p, g.brush.radius, g.brush.strength, g.brush.affectVelocity);
    }

    gLastBrushPos = curr;
}

// Reset stroke history when the mouse is released
void ofApp::mouseReleased(int x, int y, int button) {
    if (button != OF_MOUSE_BUTTON_LEFT) return;
    gHasLastBrushPos = false;
}

// React to window size changes
void ofApp::windowResized(int w, int h) {

    // Store new view size and resize post effect FBOs
    g.viewSize = { w, h };
    gPost.resize(g.viewSize);

    // Tie simulation grid to view size
    g.simSize = g.viewSize;
    gSim.resize(g.simSize);
    gGlow.resize(g.simSize.x, g.simSize.y);

    // Keep glow derivative stable after resize
    gGlow.setPrevHeight(gSim.height());
}

// Load settings JSON and update modules
void ofApp::loadSettings(const std::string & path) {
    ofJson j;

    // Try to read JSON from disk
    try {
        j = ofLoadJson(path);
    } catch (...) {
        ofLogError("ofApp") << "Failed to load settings JSON. Using defaults.";
        j = ofJson::object();
    }

    // Top level settings for sizes and frame clamp
    if (j.contains("viewSize")) g.viewSize = toIVec2(j["viewSize"], g.viewSize);
    if (j.contains("frameMaxDt")) g.frameMaxDt = j["frameMaxDt"].get<float>();

    // Nested groups for each system
    if (j.contains("water")) loadWaterParams(j["water"]);
    if (j.contains("glow")) loadGlowParams(j["glow"]);
    if (j.contains("post")) loadPostParams(j["post"]);
    if (j.contains("brush")) loadBrush(j["brush"]);

    // Apply settings by allocating and seeding all modules
    applySettings();

    // Save this snapshot so the reset button can restore it
    gInit = g;
}

// Allocate or reallocate main modules based on current settings
void ofApp::applySettings() {

    // Resize the window to match view size
    ofSetWindowShape(g.viewSize.x, g.viewSize.y);

    // Simulation resolution follows view size
    g.simSize = g.viewSize;
    gSim.setup(g.simSize);
    gSim.setParams(g.water);

    // Setup glow field with same sim resolution
    gGlow.setup(g.simSize.x, g.simSize.y, g.glow);

    // Setup post processing chain for the view size
    gPost.setup(g.viewSize, g.post);

    // Seed glow previous height to avoid a big first frame spike
    gGlow.setPrevHeight(gSim.height());
}

// Handle keyboard shortcuts that tweak state directly
void ofApp::applyHotkeys(int key) {
    switch (key) {
    case 'r':
    case 'R':
        // Reload all shaders from disk
        reloadAllShaders();
        break;
    case 'c':
    case 'C':
        // Clear sim, glow and post without changing params
        gSim.reset();
        gGlow.clear();
        gPost.reset();
        break;
    case '[':
        // Decrease brush radius
        g.brush.radius = std::max(0.005f, g.brush.radius * 0.9f);
        p_brushRadius = g.brush.radius;
        break;
    case ']':
        // Increase brush radius
        g.brush.radius = std::min(0.2f, g.brush.radius * 1.1f);
        p_brushRadius = g.brush.radius;
        break;
    case ';':
        // Weaker impulses
		g.brush.strength = std::max(0.1f, g.brush.strength * 0.9f);
        p_brushStrength = g.brush.strength;
        break;
    case '\\':
        // Stronger impulses
		g.brush.strength = std::min(4.0f, g.brush.strength * 1.1f);
        p_brushStrength = g.brush.strength;
        break;
    case 'v':
    case 'V':
        // Toggle whether the brush kicks velocity
        g.brush.affectVelocity = !g.brush.affectVelocity;
        p_affectVelocity = g.brush.affectVelocity;
        break;
    case 'g':
    case 'G':
        // Toggle glow effect
        g.glow.enabled = !g.glow.enabled;
        gGlow.setParams(g.glow);
        p_glowEnabled = g.glow.enabled;
        break;
    case 'b':
    case 'B':
        // Toggle bloom effect
        g.post.enableBloom = !g.post.enableBloom;
        gPost.setParams(g.post);
        p_enableBloom = g.post.enableBloom;
        break;
    case '1':
        // Show final tonemapped image
        debugView_ = DebugView::Final;
        break;
    case '2':
        // Show raw height field
        debugView_ = DebugView::Height;
        break;
    case '3':
        // Show raw velocity field
        debugView_ = DebugView::Velocity;
        break;
    case '4':
        // Show glow emission field
        debugView_ = DebugView::Glow;
        break;
    case '5':
        // Show surface normals
        debugView_ = DebugView::Normals;
        break;
    default:
        break;
    }
}

// Clamp frame delta so sim does not blow up after stalls
float ofApp::clampFrameDt(float rawDt) const {
    if (rawDt <= 0.0f) return 0.0f;
    return std::min(rawDt, g.frameMaxDt);
}

// Reload all shader programs for sim, glow and post
void ofApp::reloadAllShaders() {
    gSim.reloadShaders();
    gGlow.reloadShaders();
    gPost.reloadShaders();
}

// Build GUI panel and parameter groups
void ofApp::setupGui() {
    // Panel title shown in the window
    gui.setup("Controls");

    // Toggle group for main switches
    pgToggles.setName("Toggles");
    p_glowEnabled.set("Glow Enabled", g.glow.enabled);
    p_enableBloom.set("Bloom Enabled", g.post.enableBloom);
    p_affectVelocity.set("Brush Affects Speed", g.brush.affectVelocity);
    pgToggles.add(p_glowEnabled);
    pgToggles.add(p_enableBloom);
    pgToggles.add(p_affectVelocity);

    // Water group for simulation parameters
    pgSim.setName("Water");
    p_waveSpeed.set("Wave Speed", g.water.waveSpeed, 0.0f, 5.0f);
    p_viscosity.set("Viscosity", g.water.viscosity, 0.0f, 0.02f);
    p_globalDamping.set("Global Damping", g.water.globalDamping, 0.90f, 1.0f);
    p_edgeDamping.set("Edge Damping", g.water.edgeDamping, 0.80f, 1.0f);
    p_normalScale.set("Normal Scale", g.water.normalScale, 0.0f, 5.0f);
    p_edgeWidth.set("Edge Width (px)", g.water.edgeWidth, 0, 32);
    pgSim.add(p_waveSpeed);
    pgSim.add(p_viscosity);
    pgSim.add(p_globalDamping);
    pgSim.add(p_edgeDamping);
    pgSim.add(p_normalScale);
    pgSim.add(p_edgeWidth);

    // Glow group for glow buffer controls
    pgGlow.setName("Glow");
    p_threshold.set("Threshold", g.glow.threshold, 0.0f, 0.5f);
    p_halfLife.set("Half-Life (s)", g.glow.halfLife, 0.0f, 2.0f);
    p_dtClamp.set("dt Clamp (s)", g.glow.dtClamp, 0.010f, 0.200f);
    p_spreadStrength.set("Spread Strength", g.glow.spreadStrength, 0.0f, 1.0f);
    p_spreadRadiusTexels.set("Spread Radius (tx)", g.glow.spreadRadiusTexels, 0.0f, 5.0f);
    p_clampMax.set("Clamp Max", g.glow.clampMax, 0.1f, 5.0f);
    pgGlow.add(p_threshold);
    pgGlow.add(p_halfLife);
    pgGlow.add(p_dtClamp);
    pgGlow.add(p_spreadStrength);
    pgGlow.add(p_spreadRadiusTexels);
    pgGlow.add(p_clampMax);

    // Post processing group for exposure and bloom
    pgPost.setName("Post");
    p_exposure.set("Exposure", g.post.exposure, 0.2f, 3.0f);
    p_whitePoint.set("White Point", g.post.whitePoint, 0.5f, 5.0f);
    p_bloomThreshold.set("Bloom Threshold", g.post.bloomThreshold, 0.0f, 2.0f);
    p_bloomSigma.set("Bloom Sigma", g.post.bloomSigma, 0.0f, 10.0f);
    p_bloomIters.set("Bloom Iters", g.post.bloomIters, 0, 12);
    pgPost.add(p_exposure);
    pgPost.add(p_whitePoint);
    pgPost.add(p_bloomThreshold);
    pgPost.add(p_bloomSigma);
    pgPost.add(p_bloomIters);

    // Brush group for input tool tuning
    pgBrush.setName("Brush");
    p_brushRadius.set("Radius", g.brush.radius, 0.005f, 0.20f);
    p_brushStrength.set("Strength", g.brush.strength, 0.1f, 4.0f);
    pgBrush.add(p_brushRadius);
    pgBrush.add(p_brushStrength);

    // Color group for water and glow tint
    pgColors.setName("Colors");
    p_baseWaterR.set("Base Water R", g.post.baseWaterColor.r, 0.0f, 1.0f);
    p_baseWaterG.set("Base Water G", g.post.baseWaterColor.g, 0.0f, 1.0f);
    p_baseWaterB.set("Base Water B", g.post.baseWaterColor.b, 0.0f, 1.0f);
    p_glowR.set("Glow R", g.post.glowColor.r, 0.0f, 1.0f);
    p_glowG.set("Glow G", g.post.glowColor.g, 0.0f, 1.0f);
    p_glowB.set("Glow B", g.post.glowColor.b, 0.0f, 1.0f);
    pgColors.add(p_baseWaterR);
    pgColors.add(p_baseWaterG);
    pgColors.add(p_baseWaterB);
    pgColors.add(p_glowR);
    pgColors.add(p_glowG);
    pgColors.add(p_glowB);

    // Attach groups to GUI panel
    gui.add(pgToggles);
    gui.add(pgSim);
    gui.add(pgGlow);
    gui.add(pgPost);
    gui.add(pgBrush);
    gui.add(pgColors);

    // Buttons for clearing and resetting
    btnClearAll.addListener(this, &ofApp::onClearAll);
    btnResetParams.addListener(this, &ofApp::onResetParams);
    gui.add(btnClearAll.setup("<- Clear Everything"));
    gui.add(btnResetParams.setup("<- Reset Parameters"));

    // Starting position, later we anchor based on window size
    gui.setPosition(12, 12);
}

// Copy GUI values into runtime parameters
void ofApp::syncParamsFromGui() {
    // Toggles for glow, bloom and brush velocity
    g.glow.enabled = p_glowEnabled.get();
    g.post.enableBloom = p_enableBloom.get();
    g.brush.affectVelocity = p_affectVelocity.get();

    // Water sim parameters
    g.water.waveSpeed = p_waveSpeed.get();
    g.water.viscosity = p_viscosity.get();
    g.water.globalDamping = p_globalDamping.get();
    g.water.edgeDamping = p_edgeDamping.get();
    g.water.normalScale = p_normalScale.get();
    g.water.edgeWidth = p_edgeWidth.get();
    gSim.setParams(g.water);

    // Glow field parameters
    g.glow.threshold = p_threshold.get();
    g.glow.halfLife = p_halfLife.get();
    g.glow.dtClamp = p_dtClamp.get();
    g.glow.spreadStrength = p_spreadStrength.get();
    g.glow.spreadRadiusTexels = p_spreadRadiusTexels.get();
    g.glow.clampMax = p_clampMax.get();
    gGlow.setParams(g.glow);

    // Numeric post parameters
    g.post.exposure = p_exposure.get();
    g.post.whitePoint = p_whitePoint.get();
    g.post.bloomThreshold = p_bloomThreshold.get();
    g.post.bloomSigma = p_bloomSigma.get();
    g.post.bloomIters = p_bloomIters.get();

    // Colors for water and glow tint
    g.post.baseWaterColor = {
        p_baseWaterR.get(),
        p_baseWaterG.get(),
        p_baseWaterB.get()
    };
    g.post.glowColor = {
        p_glowR.get(),
        p_glowG.get(),
        p_glowB.get()
    };

    // Send updated post parameters to PostFX
    gPost.setParams(g.post);

    // Brush radius and strength
    g.brush.radius = p_brushRadius.get();
    g.brush.strength = p_brushStrength.get();
}

// Clear simulation and buffers when button is pressed
void ofApp::onClearAll() {
    gSim.reset();
    gGlow.clear();
    gPost.reset();
}

// Restore parameters to their original loaded values
void ofApp::onResetParams() {
    // Toggles for glow, bloom and brush
    p_glowEnabled = gInit.glow.enabled;
    p_enableBloom = gInit.post.enableBloom;
    p_affectVelocity = gInit.brush.affectVelocity;

    // Water parameters
    p_waveSpeed = gInit.water.waveSpeed;
    p_viscosity = gInit.water.viscosity;
    p_globalDamping = gInit.water.globalDamping;
    p_edgeDamping = gInit.water.edgeDamping;
    p_normalScale = gInit.water.normalScale;
    p_edgeWidth = gInit.water.edgeWidth;

    // Glow parameters
    p_threshold = gInit.glow.threshold;
    p_halfLife = gInit.glow.halfLife;
    p_dtClamp = gInit.glow.dtClamp;
    p_spreadStrength = gInit.glow.spreadStrength;
    p_spreadRadiusTexels = gInit.glow.spreadRadiusTexels;
    p_clampMax = gInit.glow.clampMax;

    // Post numeric parameters
    p_exposure = gInit.post.exposure;
    p_whitePoint = gInit.post.whitePoint;
    p_bloomThreshold = gInit.post.bloomThreshold;
    p_bloomSigma = gInit.post.bloomSigma;
    p_bloomIters = gInit.post.bloomIters;

    // Color sliders for water and glow
    p_baseWaterR = gInit.post.baseWaterColor.r;
    p_baseWaterG = gInit.post.baseWaterColor.g;
    p_baseWaterB = gInit.post.baseWaterColor.b;
    p_glowR = gInit.post.glowColor.r;
    p_glowG = gInit.post.glowColor.g;
    p_glowB = gInit.post.glowColor.b;

    // Brush controls
    p_brushRadius = gInit.brush.radius;
    p_brushStrength = gInit.brush.strength;

    // Push restored GUI values back into runtime params
    syncParamsFromGui();

    // Keep glow derivative stable right after reset
    gGlow.setPrevHeight(gSim.height());
}
