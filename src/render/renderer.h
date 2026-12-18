// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <deque>
#include <vector>

#include <glm/glm.hpp>

#include "game/game.h"
#include "render/camera.h"
#include "render/farm.h"
#include "render/clock.h"
#include "render/grass.h"
#include "render/hud.h"
#include "render/mesh.h"
#include "render/particles.h"
#include "render/post.h"
#include "render/precipitation.h"
#include "render/scenery.h"
#include "render/shader.h"
#include "render/sky_life.h"
#include "render/night_life.h"
#include <future>

#include "game/memory.h"
#include "render/snake_path.h"
#include "render/terrain.h"
#include "render/trees.h"
#include "render/weather.h"
#include "render/weather_fx.h"
#include "render/wildlife.h"
#include "render/wind.h"

namespace render {

struct UiState
{
    bool showHelp = false;
    bool showStats = false;
    bool showPath = false;
    bool showGameHud = true;     // score panel, banners
    bool showKeysHint = true;    // "F1: help" (not in a video)
    bool fadeOnRestart = true;   // fade to black before an automatic restart
    float fps = 0.0f;
    std::string matchLine;       // two players: the round and the score of the match
    std::string roundTitle;      // two players: who won the round (replaces the banner)
    // Drawn over everything (menus): hud, width, height, text scale.
    std::function<void(Hud&, float, float, float)> overlay;
};

// Graphics quality: how much grass, and the post-processing effects.
enum class Quality { Low, Medium, High };

class Renderer
{
public:
    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Throws std::runtime_error if a shader does not compile.
    void init(const snake::GameConfig& config, Quality quality = Quality::High);
    // A new board size or new rules: rebuilds what depends on them.
    void setConfig(const snake::GameConfig& config);
    void setQuality(Quality q);
    // Temporal anti-aliasing (smooths the thin grass and far details that
    // shimmer when the camera moves). Not in split screen.
    void setTaa(bool on) { taa_ = on; }
    bool taa() const { return taa_; }
    // The size of the next frames (the camera frames the board for it).
    void setViewportSize(int width, int height);

    // Feeds the game events (apple eaten, death...) to the animations.
    void onEvents(const snake::GameEvents& events, const snake::Game& game);
    // Advances the animations by dt seconds.
    void update(float dt, const snake::Game& game);
    // Draws a frame into `targetFbo` (0 = the window).
    void render(const snake::Game& game, int width, int height, GLuint targetFbo, const UiState& ui);

    Camera& camera() { return camera_; }
    // Two players: each one sees its own snake, on its half of the window.
    // The street lamps' shadows (on unless the quality is low); off: as without.
    void setLampShadows(bool on) { lampShadowsAllowed_ = on; }
    bool lampShadowsOn() const { return lampShadowOn_; }
    void setSplitScreen(bool on) { split_ = on; }
    // Where the autumn leaves lie along the walls (for the tests).
    std::vector<glm::vec3> leafPositions() const
    {
        std::vector<glm::vec3> out;
        for (const LeafBit& b : leafPile_) out.push_back(b.pos);
        return out;
    }
    // Where an animal from the forest is, p cells along its way, in the
    // meadow too (for the tests).
    glm::vec2 visitorAt(const snake::Visitor& v, float p) const { return glm::vec2(visitorPoint(v, p)); }
    // The farm animals' hoofprints in the snow or the mud (for the tests).
    std::vector<glm::vec2> farmPrintPositions() const
    {
        std::vector<glm::vec2> out;
        for (const Print& p : farmPrints_) out.push_back(p.pos);
        return out;
    }
    const farm::Herd& herd() const { return herd_; }
    const scenery::Layout& sceneryLayout() const { return scenery_; }
    // What the animals of the forest go round in the meadow besides the
    // scenery (tree trunks, rocks), and how far they keep from it (for the tests).
    const scenery::MeadowObstacles& meadowObstacles() const { return meadowObstacles_; }
    static float meadowBody(snake::VisitorKind kind);
    // The wild snake's body (for the tests).
    const SnakePath& wildSnakePath() const { return wildLook_.path; }
    bool splitScreen() const { return split_; }
    const Wind& wind() const { return wind_; }
    Wind& wind() { return wind_; }
    Weather& weather() { return weather_; }
    // Waterfalls, hail, spindrift, frost and fog banks.
    WeatherFx& weatherFx() { return weatherFx_; }
    Clock& clock() { return clock_; }
    // A lightning bolt: on the board (at that point) or in the meadow (null).
    void lightning(const glm::vec3* boardHit);
    // 0 grass snake, 1 green tree python, 2 coral snake, 3 albino, 4 viper, 5 golden.
    void setSpecies(int species);
    void setSpecies2(int species);
    // Animal sounds to play.
    bool takeChirp(glm::vec3* at) { return wildlife_.takeChirp(at); }
    bool takeCry() { return wildlife_.takeCry(); }
    // The snake hisses (a bear came close).
    bool takeHiss()
    {
        const bool e = hissEvent_;
        hissEvent_ = false;
        return e;
    }
    // The eagle beats its wings: how loud, and where.
    bool takeWingFlap(float* volume, float* pan)
    {
        if (!flapEvent_) return false;
        flapEvent_ = false;
        *volume = flapVolume_;
        *pan = flapPan_;
        return true;
    }
    // What the past games left: worn paths, flowers, moss, the orchard.
    void setMemory(const snake::WorldMemory* memory) { memory_ = memory; }
    // Sounds of the place around the camera: a brook near the water, the
    // wind higher up, birds on the side of the trees, the rain on rock.
    struct Ambience
    {
        float brook = 0.0f;      // 0..1
        float brookPan = 0.0f;   // -1..1
        float altitude = 0.0f;   // 0 down on the ground .. 1 high up
        float birdPan = 0.0f;    // -1..1: where the trees are, seen from the camera
        float rock = 0.0f;       // 0 the rain falls on grass .. 1 on rock
    };
    Ambience ambience(const snake::Game& game) const;
    // Screenshots: the close-up camera looks at the animal from the forest.
    void setWatchAnimal(bool on) { watchAnimal_ = on; }
    // Screenshots: the close-up camera looks at the scenery (0 no, 1 the
    // cottage, 2 the pond, 3 the weather vane, 4 towards the town, 5 the
    // cows, 6 the sheep, 7 a horse).
    void setWatchScenery(int what) { watchScenery_ = what; }
    // Label shown during the replay of a death.
    void setReplayLabel(bool on) { replayLabel_ = on; }
    // -1 (left of the screen) .. 1 (right): to place sounds.
    float screenPan(const glm::vec3& world) const;
    // True once per shed skin (for the sound).
    // A thunder clap to play: after `delay` seconds (the light comes first).
    // A grapnel caught on a rim (for the sound).
    bool takeClink(float* pan)
    {
        if (!clinkEvent_) return false;
        clinkEvent_ = false;
        *pan = clinkPan_;
        return true;
    }
    // Ropes on the walls, for the tests: how many there are, and how many
    // of them are tied to a snake.
    int ropeCount(int snake = 0) const;
    int ropesTied(int snake = 0) const;
    void clearRopes();
    bool takeThunder(float* delay, float* volume, float* pan)
    {
        if (!thunderEvent_) return false;
        thunderEvent_ = false;
        *delay = thunderDelay_;
        *volume = thunderVolume_;
        *pan = thunderPan_;
        return true;
    }
    // Sky and night life at once (screenshots): "starlings", "geese",
    // "bats" or "chorus" (the frogs on a rainy night). False: unknown name.
    bool startLife(const std::string& name);
    // Sounds: geese honking far up, the frogs' chorus (where: -1..1).
    bool takeHonk(float* pan);
    bool takeChorus(float* pan);
    // A farm animal calls: 0 a cow, 1 a sheep, 2 a horse; how loud (0..1,
    // fainter far from the camera) and where (-1..1).
    bool takeFarmCall(int* kind, float* volume, float* pan);
    // Where the owl sits between its hunts, in the game's coordinates (see
    // snake::Game::setOwlPerch); false before the trees are there.
    bool owlPerch(float* x, float* y, float* z) const;
    bool takeShedEvent()
    {
        const bool e = shedEvent_;
        shedEvent_ = false;
        return e;
    }

private:
    struct Object;

    void buildBoard();
    void updateEnvironment(float dt);
    void buildGrass();
    void renderShadowMap(const snake::Game& game);
    void renderLampShadows(const snake::Game& game);
    // For the chase camera: the wall snake k is on or about to go onto.
    void wallAhead(const snake::Game& game, int k, Camera::Input& ci) const;
    void drawObjects(Shader& shader, bool shadowPass, const snake::Game& game);
    // Draws a mesh: mesh, model, material, colour, flash, casts a shadow.
    using DrawFn = std::function<void(const Mesh&, const glm::mat4&, int, const glm::vec3&, float, bool)>;
    void drawWorld(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    void drawTrees(Shader& s, bool shadowPass, const DrawFn& draw);
    void drawLife(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    void drawSnakes(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    void drawGhost(const snake::Game& game);
    void drawPopups(const glm::mat4& viewProj, float width, float height, float scale);
    // Copies of the snake shifted by the board size, when the edges are connected.
    std::vector<glm::vec2> wrapOffsets() const;
    void drawOverlay(const snake::Game& game, const glm::mat4& viewProj);
    void drawHud(const snake::Game& game, int width, int height, const UiState& ui);
    void setLitCommon(Shader& s, const glm::mat4& viewProj);
    void setCloudUniforms(Shader& s, const glm::vec3& eye);

    glm::mat4 headTransform(float extraScale = 1.0f) const;
    glm::vec3 headPosition() const;
    glm::vec3 headForward() const;
    glm::vec3 headUp() const;
    // Height of the ground at a point (the levels of the 3D map).
    float groundZ(const glm::vec2& p) const;
    void drawSilhouette(const glm::mat4& viewProj);
    // One view of the scene (seen by view_), into a part of the target.
    void renderView(const snake::Game& game, int x, int width, int height, GLuint targetFbo, const UiState& ui);
    void buildLamps();
    // Where an animal from the forest is, p cells along its way.
    glm::vec3 visitorPoint(const snake::Visitor& v, float p) const;
    // Its way across the meadow from that cell at the edge, out that side,
    // for an animal that keeps `body` from the trunks and the rocks (planned
    // once: round the paddocks, the pond, the cottage, the trees, the rocks).
    const scenery::MeadowWay& meadowWay(snake::Cell edge, snake::Dir out, float body) const;
    struct WayEntry { snake::Cell cell; snake::Dir out; float body; scenery::MeadowWay way; };
    mutable std::vector<WayEntry> ways_;   // (cleared with the scenery)
    void updateLamps(float dt);
    // The animations of one snake (the one cur_ designates).
    void updateLook(float dt, const snake::Game& game);

    snake::GameConfig config_;
    snake::Board board_;
    unsigned boardRevision_ = 0;
    float extent_ = 9.0f;
    Quality quality_ = Quality::High;
    bool taa_ = false;
    unsigned taaFrame_ = 0;
    bool taaPrevValid_ = false;
    glm::mat4 taaPrevViewProj_{ 1.0f };   // the previous frame's, without the sub-pixel shift
    glm::vec3 taaPrevEye_{ 0.0f };
    int taaPrevMode_ = -1;
    int viewWidth_ = 1280;
    int viewHeight_ = 720;
    glm::mat4 lastViewProj_{ 1.0f };

    Shader lit_;
    Shader grassShader_;
    Shader precipShader_;
    Shader shadow_;
    Shader sky_;
    Shader clouds_;   // the low clouds, at low resolution
    GLuint cloudFbo_ = 0, cloudTex_ = 0;
    int cloudW_ = 0, cloudH_ = 0;
    bool cloudTexOn_ = false;   // drawn for the view being drawn (not in the reflection)
    glm::mat4 cloudViewProj_{ 1.0f };
    Shader overlay_;
    Shader particleShader_;
    Shader hudShader_;

    Mesh ground_;
    Mesh walls_;
    Mesh terrainTops_;           // the 3D map
    Mesh terrainCliffs_;
    Mesh terrainRock_;
    Mesh rope_;
    // A rope on a wall (3D map), as a chain of points: see renderer_rope.cpp.
    struct Rope
    {
        static constexpr int kPoints = 20;
        glm::vec3 p[kPoints]{};
        glm::vec3 prev[kPoints]{};
        glm::vec3 anchor{ 0.0f };    // the piton or the grapnel, on the rim
        glm::vec3 tip{ 0.0f };       // where the far end is now (flying, or at the anchor)
        glm::vec3 wallOut{ 0.0f };   // out of the wall it hangs on
        glm::vec3 throwFrom{ 0.0f };
        float face = 0.0f;           // the face of the wall: dot(p, wallOut) >= face
        float top = 0.0f;            // the top of the wall
        float length = 1.0f;
        float throwT = 1.0f;         // < 1: the grapnel is still flying to the rim
        float life = 0.0f;           // after it was let go: seconds before it is pulled up
        bool active = false;
        bool attached = false;       // tied to the snake
        bool hook = false;           // a grapnel (thrown) rather than a piton
    };
    glm::vec3 ropeEnd() const;
    void startRope(const glm::vec3& anchor, const glm::vec3& wallOut, float face, bool thrown);
    void letGoRope();
    void updateRopes(float dt, const snake::Game& game);
    void drawRopes(const DrawFn& drawFn, float headScale);
    void buildRopeMesh();
    bool clinkEvent_ = false;
    float clinkPan_ = 0.0f;
    Mesh beam_;                  // the cone of light under a street lamp
    Mesh ring_;
    Mesh apple_;
    Mesh leaf_;
    Mesh stem_;
    Mesh head_;
    Mesh eye_;
    Mesh tongue_;
    Mesh disc_;
    Mesh mouseBody_;
    Mesh mouseEar_;
    Mesh mouseTail_;
    Mesh bead_;                  // small sphere: mouse eyes and nose
    Mesh ghost_;                 // shed skin
    std::vector<std::unique_ptr<Mesh>> rockMeshes_;
    struct RockInstance { int mesh; glm::mat4 model; glm::vec3 tint{ 1.0f }; };
    std::vector<RockInstance> rocks_;

    // Trees around the board.
    struct TreeType { std::unique_ptr<Mesh> trunk; std::unique_ptr<Mesh> foliage; float height; bool round; };
    std::vector<TreeType> treeTypes_;
    struct TreeInstance { int type; glm::mat4 model; glm::vec2 pos; float scale; float phase; glm::vec3 tint; float shake = 0.0f; };
    std::vector<TreeInstance> trees_;
    float leafTimer_ = 0.0f;
    glm::vec4 treeSway(const TreeInstance& t) const;

    GLuint emptyVao_ = 0;
    GLuint puddleTex_ = 0;       // the board's puddles, one texel per cell
    // The scene seen in the water (half size), drawn when there is water.
    GLuint reflFbo_ = 0;
    GLuint reflTex_ = 0;
    GLuint reflDepth_ = 0;
    int reflW_ = 0;
    int reflH_ = 0;
    bool reflectionPass_ = false;
    bool waterAbout_ = false;
    glm::vec3 wade_[2]{ glm::vec3(0.0f), glm::vec3(0.0f) };   // x, y, strength
    float ice_ = 0.0f;
    void drawSky(const glm::mat4& viewProj, const glm::vec3& cameraPos);
    void renderClouds(const glm::mat4& viewProj, const glm::vec3& eye, int width, int height);
    void renderReflection(const snake::Game& game, const glm::mat4& proj, const glm::mat4& view, int width, int height);
    std::vector<unsigned char> puddleBytes_;
    GLuint shadowFbo_ = 0;
    GLuint shadowTex_ = 0;
    // The sharper shadows around what the camera looks at.
    GLuint shadowNearFbo_ = 0;
    GLuint shadowNearTex_ = 0;
    glm::mat4 lightViewProjNear_{ 1.0f };
    bool shadowNearOn_ = false;
    int shadowSize_ = 3072;
    // The street lamps' shadows at night: one map for each lamp, looking down
    // from its lantern (a quarter of one texture each). What stands still is
    // drawn now and then, in one texture; what moves, each frame, in another.
    static constexpr int kLampShadowSize = 2048;
    GLuint lampFbo_ = 0;
    GLuint lampTex_ = 0;
    GLuint lampStillFbo_ = 0;
    GLuint lampStillTex_ = 0;
    glm::mat4 lampViewProj_[4]{};
    bool lampShadowOn_ = false;
    bool lampStillDirty_ = true;   // every lamp's still part must be drawn again
    int lampStillNext_ = 0;        // the lamp whose still part is redrawn next
    float lampStillTime_ = 0.0f;
    int lampPass_ = 0;             // drawing a lamp's map: 1 what stands still, 2 what moves
    bool lampShadowsAllowed_ = true;
    glm::mat4 lightViewProj_{ 1.0f };

    Camera camera_;
    Camera camera2_;             // split screen: the second player's
    std::vector<unsigned char> puddleSent_;   // what the puddle texture holds
    glm::mat4 cullViewProj_{ 1.0f };   // frustum culling of the objects drawn next
    bool cullView_ = false;
    Camera* view_ = &camera_;    // the camera of the view being drawn
    int viewSnake_ = 0;          // the snake that view follows
    bool split_ = false;
    Particles particles_;
    Hud hud_;
    Wind wind_;
    Grass grass_;
    Trail trail_;
    PostProcess post_;
    glm::vec2 cloudOffset_{ 0.0f };
    Weather weather_;
    Precipitation precip_;
    WeatherFx weatherFx_;
    Shader waterFxShader_;
    // The variants of lit_ and grassShader_ with the costly weather effects
    // (shaders::kFxWater, kFxFog); the one in use is swapped into lit_.
    GLuint fogBankTex_ = 0;      // the pattern of the fog banks (unit 9)
    GLuint frostTex_ = 0;        // the frost crystals (unit 10)
    Shader litPool_[4];
    Shader grassPool_[2];
    int litVariant_ = 0;
    int grassVariant_ = 0;
    void buildShaderVariants();
    void selectShaderVariants();
    void updateWeatherFx(float dt);
    // The colour of something white in the light of the moment (as displayed).
    glm::vec3 displayedWhite() const;
    Clock clock_;
    Wildlife wildlife_;
    Mesh frogBody_;
    int species_ = 0;
    glm::vec3 iris_{ 0.98f, 0.86f, 0.30f };
    bool replayLabel_ = false;

    glm::vec3 lightDir_{ 0.55f, -0.62f, 0.62f };   // sun, or moon at night
    glm::vec3 lightColor_{ 2.0f };
    glm::vec3 sunVisualDir_{ 0.55f, -0.62f, 0.62f };
    float night_ = 0.0f;
    glm::vec4 season_{ 0.0f, 1.0f, 0.0f, 0.0f };
    float frost_ = 0.0f;
    glm::vec3 glowPos_{ 0.0f };
    glm::vec3 glowColor_{ 0.0f };

    // Everything about the look of a snake (two in a two players game).
    struct Look
    {
        SnakePath path;
        BodyStyle style;
        MeshData bodyData;
        Mesh body;
        glm::vec3 planarForward{ 0.0f, 1.0f, 0.0f };   // last direction of the head on the ground
        float climb = 0.0f;          // 0..1 going up a wall
        float rappel = 0.0f;         // 0..1 going down a wall
        float traverse = 0.0f;       // 0..1 going along a wall
        std::array<Rope, 3> ropes{};
        int ropeCurrent = -1;        // the rope tied to the snake, if any
        int ropeKey = -1;            // the wall column and move it is for
        MeshData ropeData;           // all its ropes, as smooth tubes
        Mesh ropeMesh;
        float pebbleTimer = 0.0f;
        float growth = 0.0f;         // 0 juvenile .. 1 adult
        float headYaw = 0.0f;        // looking towards the food
        float headPulse = 0.0f;
        float tongueTimer = 1.5f;
        float tongueT = -1.0f;       // < 0: tongue retracted
        float lookUp = 0.0f;         // 0..1 watching the eagle
        float hissCooldown = 0.0f;
        float wet = 0.0f;            // the skin: wet, dusty, snowy (0..1)
        float dust = 0.0f;
        float snow = 0.0f;
        float breathTimer = 1.0f;
        float bowTimer = 0.0f;
        float scared = 0.0f;         // 0..1: a big animal close by: the colours go dark
        float swim = 0.0f;           // 0..1: in the flood, the head held up
    };
    // What the past games left.
    const snake::WorldMemory* memory_ = nullptr;
    uint32_t memoryVersion_ = 0;
    int memoryW_ = 0, memoryH_ = 0;
    uint32_t memoryBoard_ = 0;
    // Snow heaped on and around the walls (rebuilt as the cover changes).
    // It is built on a helper thread (a rebuild takes milliseconds: done in
    // the frame, it made the motion stutter while it snowed).
    Mesh snowMesh_;
    float snowBuilt_ = -1.0f;
    uint32_t snowBoard_ = 0;
    std::future<MeshData> snowJob_;
    uint32_t snowJobBoard_ = 0;
    GLuint memoryTex_ = 0;
    std::vector<unsigned char> memoryBytes_;
    void updateMemory(const snake::Game& game);
    void drawMemory(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    // The wild snake (rare).
    Look wildLook_;
    float wildRaise_ = 0.0f;        // the head raised, looking around (it stopped)
    float resetTime_ = -10.0f;      // when the current game started (renderer clock)
    void drawWildSnake(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    // Glow-worms along the foot of the walls, on summer nights.
    std::vector<glm::vec3> glowWorms_;
    // Personality: the snake is drowsy on quiet nights; it watches the eagle.
    float sleepy_ = 0.0f;
    bool eagleNear_ = false;
    glm::vec3 eaglePos_{ 0.0f };
    bool hissEvent_ = false;
    bool flapEvent_ = false;
    float flapVolume_ = 0.0f;
    float flapPan_ = 0.0f;
    float lastFlapCycle_ = -1.0f;
    Look looks_[2];
    int cur_ = 0;                    // the snake being updated or drawn
    int lookCount_ = 1;
    Look& L() { return looks_[cur_]; }
    const Look& L() const { return looks_[cur_]; }
    int eatenBy_ = 0;
    int species2_ = 2;               // the second player's snake
    glm::vec3 iris2_{ 0.25f, 0.18f, 0.12f };

    // Street lamps at the corners: on at dusk, off at dawn.
    struct Lamp
    {
        glm::vec3 foot{ 0.0f };
        glm::vec3 top{ 0.0f };       // top of the pole, where the arm starts
        glm::vec3 head{ 0.0f };      // the lantern
        glm::vec3 inward{ 0.0f };    // horizontal, towards the board
        float threshold = 0.05f;     // sun elevation under which it comes on
        float on = 0.0f;             // 0..1 (warming up)
        bool wanted = false;
        float level = 0.0f;          // light given, with the flicker of the start
    };
    Lamp lamps_[4];

    // The animal from the forest that is about.
    // The animals from the forest (the visitor, and the fox after it).
    struct VisitorAnim
    {
        float phase = 0.0f;      // walking cycle
        float lastPos = 0.0f;
        float yaw = 0.0f;
        bool seen = false;
        bool antlers = true;
        float printStep = 0.0f;  // distance since the last footprint
        int printSide = 0;
        float shake = 0.0f;      // shaking off the rain or the snow
        bool wasPaused = false;
    };
    VisitorAnim anims_[2];
    float hedgehogCurl_ = 0.0f;  // 0 walking .. 1 rolled into a ball
    float eagleYaw_ = 0.0f;      // to bank into the turns
    float eagleBank_ = 0.0f;
    float seedTimer_ = 0.0f;
    float treeSnowTimer_ = 0.0f;
    float breathTimer_ = 1.0f;
    // Birds startled out of the trees by the lightning.
    struct FleeBird { glm::vec3 pos; glm::vec3 vel; float life; float phase; };
    std::vector<FleeBird> fleeBirds_;
    // Small life: grasshoppers jumping away from the snake, bees, a
    // dragonfly over the puddles, moths around the lamps.
    struct Insect { int kind; glm::vec3 pos; glm::vec3 vel; glm::vec3 target; float life; float phase; float retarget; int home; };
    std::vector<Insect> insects_;
    float hopperTimer_ = 0.0f;
    float splashTimer_ = 0.0f;
    float dripTimer_ = 0.0f;
    void updateLife(float dt, const snake::Game& game);
    void drawContactShadows(const snake::Game& game, const std::function<void(const glm::vec2&, const glm::vec2&, float, float)>& decal);

    // Footprints of the animals, in the snow and in the mud.
    struct Print
    {
        glm::vec2 pos;
        float angle;
        glm::vec2 size;
        float age;
        bool snow;
        int shape = 0;           // 0 a soft mark, 1 the rim of a horseshoe
    };
    std::deque<Print> prints_;   // (the oldest go from the front: a deque)
    // The farm animals' (kept apart: they walk a lot, and would push the
    // forest animals' tracks out; they go with the board).
    std::deque<Print> farmPrints_;
    static constexpr size_t kMaxPrints = 400;
    static constexpr size_t kMaxFarmPrints = 600;
    static constexpr float kPrintLife = 30.0f;       // seconds (they fade out over the last 40%)
    static constexpr float kFarmPrintLife = 90.0f;
    // Snow on the ground, or mud after the rain: the animals leave prints.
    bool softGround() const { return weather_.snowCover() > 0.15f || weather_.wet() > 0.35f; }
    void addPrints(const snake::Visitor& v, VisitorAnim& a);
    void addFarmPrints();

    // The sky at night: shooting stars, and the northern lights some winter nights.
    float meteorTimer_ = 8.0f;
    float meteorT_ = -1.0f;      // < 0: none
    glm::vec3 strikeAt_{ 0.0f, 30.0f, 0.0f };  // where the last lightning struck (lights the clouds)
    glm::vec3 meteorStart_{ 0.0f };
    glm::vec3 meteorVel_{ 0.0f };
    float aurora_ = 0.0f;
    float groundMist_ = 0.0f;

    // Autumn: leaves piling up along the walls; the snakes scatter them.
    struct LeafBit
    {
        glm::vec3 pos;
        float yaw;
        float tilt;
        int color;
    };
    std::vector<LeafBit> leafPile_;
    float leafPileTimer_ = 0.0f;
    bool leafPileDirty_ = true;
    Mesh leafPileMesh_[3];
    MeshData leafShape_;
    void updateLeafPile(float dt, const snake::Game& game);
    // What lies on (or around) the board, made for the previous one: put on
    // the new board, or taken away.
    void onNewBoard(bool sameSize);
    bool watchAnimal_ = false;

    // On the walls of the 3D map.

    // Personality.
    float flinch_ = 0.0f;
    float pauseTime_ = 0.0f;
    float yawn_ = 0.0f;
    float autumnTimer_ = 0.0f;

    // Light and fog of the moment (they follow the weather).
    glm::vec3 sunColor_{ 1.0f };
    glm::vec3 fillColor_{ 0.2f };
    glm::vec3 skyColor_{ 0.4f };
    glm::vec3 groundColor_{ 0.2f };
    glm::vec3 fogColor_{ 0.7f };
    glm::vec3 zenithColor_{ 0.2f };
    float fogDensity_ = 0.05f;
    bool thunderEvent_ = false;
    float thunderDelay_ = 0.0f;
    float thunderVolume_ = 1.0f;
    float thunderPan_ = 0.0f;


    // Animation state.
    float time_ = 0.0f;
    bool eatenVisible_ = false;
    glm::vec3 eatenPos_{ 0.0f };
    float eatenT_ = 0.0f;
    float newBestTimer_ = 0.0f;
    float flash_ = 0.0f;
    bool dying_ = false;
    bool deathPuffDone_ = false;
    float crumbleAcc_ = 0.0f;
    std::mt19937 rng_{ 77u };

    // Shedding: the skin gets dull, then the snake leaves it behind.
    int applesSinceShed_ = 0;
    float shed_ = 0.0f;
    bool ghostVisible_ = false;
    float ghostT_ = 0.0f;
    bool shedEvent_ = false;

    // Bonus items.
    float sparkleTimer_ = 0.0f;
    float mouseYaw_ = 0.0f;
    glm::vec3 mousePos_{ 0.0f };

    // Sky and night life (renderer_night.cpp).
    SkyLife skyLife_;
    NightChorus chorus_;
    PerchedOwl owl_;
    unsigned owlBoard_ = ~0u;
    glm::vec3 owlTrunk_{ 0.0f };
    void updateNightLife(float dt, const snake::Game& game);
    void drawNightLife(Shader& s, bool shadowPass, const snake::Game& game, const DrawFn& draw);
    void drawVocalSac(const glm::mat4& frog, float sac, const DrawFn& draw);
    void drawSkyLife(const glm::mat4& viewProj);
    void drawFish(const snake::Game& game);
    // The close-up camera (screenshots) on a fish, a frog, or the owl.
    void watchNightLife(const snake::Game& game, Camera::Input& ci) const;

    // Floating "+3" texts.
    struct Popup { glm::vec3 pos; std::string text; glm::vec4 color; float t; };
    std::vector<Popup> popups_;

    // The scenery around the board (renderer_scenery.cpp): a cottage at the
    // edge of the forest, a pond in the meadow, the glow of a distant town,
    // a weather vane on one of the lamps. New places every game.
    scenery::Layout scenery_;
    uint32_t scenerySeed_ = 0;
    scenery::MeadowObstacles meadowObstacles_;   // trunks and rocks (with the scenery)
    std::vector<float> rockReach_;               // how far each rock mesh reaches out (unit scale)
    Mesh cottage_[6];                // walls, timber, roof, stone, wood, glass
    glm::mat4 cottageModel_{ 1.0f };
    glm::vec3 chimneyTop_{ 0.0f };   // local
    std::vector<glm::vec3> cottageWindows_;
    std::vector<glm::vec3> cottageWindowNormals_;
    Mesh vaneFixed_;
    Mesh vaneArrow_;
    scenery::Vane vane_;
    Mesh reeds_[4];
    Mesh cattails_[4];
    Mesh lilyPads_;
    Mesh lilyPetals_;
    Mesh lilyHearts_;
    float smokeTimer_ = 0.0f;
    float windowLight_ = 0.0f;
    float townGlow_ = 0.0f;
    float pondIce_ = 0.0f;
    float pondDrop_ = 0.0f;
    bool pondReflect_ = false;       // the pond is in view: the reflection is drawn for it
    glm::vec2 pondReflScale_{ 1.0f };   // the pond's own reflection is a smaller copy (quarter size)
    int watchScenery_ = 0;
    void watchScenery(Camera::Input& ci) const;
    void buildScenery();
    void updateScenery(float dt, const snake::Game& game);
    void drawScenery(Shader& s, bool shadowPass, const DrawFn& draw);
    void drawSceneryOverlay(const glm::mat4& viewProj);
    void setSceneryUniforms(Shader& s) const;
    // The farm (renderer_farm.cpp): cows and sheep in their paddocks, two
    // horses in the meadow; placed again with the scenery.
    struct FarmMeshes
    {
        Mesh body, neck, head, tail, upper, lower;
    };
    FarmMeshes farmMeshes_[farm::kSpeciesCount];
    Mesh fences_[2];
    farm::Herd herd_;
    void buildFarm();
    void updateFarm(float dt, const snake::Game& game);
    void drawFarm(Shader& s, bool shadowPass, const DrawFn& draw);
    void watchFarm(Camera::Input& ci) const;
    void drawFarmShadows(const std::function<void(const glm::vec2&, const glm::vec2&, float, float)>& decal) const;
    // Where the pond is on the screen (pixels of a w x h target), if in view.
    bool pondOnScreen(const glm::mat4& viewProj, int w, int h, int rect[4]) const;
    // The reflection for the pond alone: that part of the screen, and only
    // what can be seen in it (the sky, the trees, the scenery).
    void renderPondReflection(const snake::Game& game, const glm::mat4& proj, const glm::mat4& view, int width, int height,
                              const int rect[4]);
};

} // namespace render
