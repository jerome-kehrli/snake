// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================

#pragma once

#include <cstdint>
#include <deque>
#include <random>
#include <string>
#include <vector>

#include "game/autopilot.h"
#include "game/board.h"
#include "game/types.h"

namespace snake {

struct GameConfig
{
    int width = 18;               // BOARD_SIZE of the original game
    int height = 18;
    int initialLength = 4;        // head included
    float baseSpeed = 2.5f;       // cells per second (same as the original game)
    // Top speed from growing, relative to baseSpeed. A hot afternoon (+10 %)
    // and hunger (+6 %) come on top: about x2.9 at the very most.
    float maxSpeedFactor = 2.5f;
    int lengthForMaxSpeed = 180;  // the speed grows linearly with the length, up to this one
    bool wrap = false;            // leaving the board on one side enters it on the other
    bool terrain = false;         // the 3D map: four levels, with walls to climb (no wrap then)
    bool ladders = false;         // half 3D: the walls are only climbed on ladders
    int obstacles = 0;            // rocks on the board
    bool bonuses = true;          // golden apples and mice
    int players = 1;              // 1, or 2 snakes on the same board
    bool visitors = true;         // animals from the forest crossing the board now and then
    int maxMushrooms = 3;         // a few poisonous mushrooms (0 to this many) on every new board
    float deathDuration = 2.4f;   // seconds of death animation before restart
    float winDuration = 4.0f;

    // Bonus items.
    float goldenChance = 0.22f;   // after each apple
    float mouseChance = 0.14f;
    float goldenLife = 9.0f;      // seconds before it vanishes
    float mouseLife = 25.0f;
    float mouseStepTime = 0.55f;  // seconds between two moves of the mouse
    float frogChance = 0.4f;      // after each apple, while it rains
    float frogLife = 24.0f;
    float frogStepTime = 1.1f;    // frogs hop, slowly
    float scorchTime = 20.0f;     // a cell struck by lightning stays blocked that long
    float visitorDelayMin = 15.0f;  // seconds between two animals from the forest
    float visitorDelayMax = 45.0f;
    int maxFish = 3;              // small fish in the flood, at most
    // Seconds between two darts of a fish; fleeing, it goes only a little
    // quicker: slower than the snake swimming (it can catch one).
    float fishStepTime = 1.4f;
    float fishFleeFactor = 0.8f;  // (the time between two darts, when it flees)
    int fishChaseDistance = 6;    // the auto-pilot goes for a fish this close (cells)

    float maxSpeed() const { return baseSpeed * maxSpeedFactor; }
};

// Windfall: an apple blown off a tree in autumn. The hedgehog is no food:
// it rolls into a ball of spines, deadly to bite.
// Fish: they dart about in the flood (3D maps), and only live while it lasts.
enum class FoodKind { Apple, Golden, Mouse, Frog, Rabbit, Windfall, Hedgehog, Fish };

inline int foodValue(FoodKind k)
{
    switch (k) {
    case FoodKind::Apple: return 1;
    case FoodKind::Golden: return 3;
    case FoodKind::Frog: return 2;
    case FoodKind::Rabbit: return 4;
    case FoodKind::Windfall: return 1;
    case FoodKind::Hedgehog: return 0;
    case FoodKind::Fish: return 2;
    default: return 5;
    }
}
inline int foodGrowth(FoodKind k)
{
    switch (k) {
    case FoodKind::Apple: return 1;
    case FoodKind::Golden: return 2;
    case FoodKind::Frog: return 2;
    case FoodKind::Rabbit: return 2;
    case FoodKind::Windfall: return 1;
    case FoodKind::Hedgehog: return 0;
    case FoodKind::Fish: return 1;
    default: return 3;
    }
}

// Animals from the forest: they come out of the trees, cross the ground
// level of the board, and go back into the forest. The snake may eat the
// rabbit; the deer and the bear are big, and deadly to run into.
// The fox comes at night, after a rabbit.
// The wild snake is rare: a slim black racer with a yellow collar slips
// out of the forest, makes for the apple (it may well take it), and goes
// back. Deadly to run into, like the big animals.
enum class VisitorKind { Rabbit, Deer, Bear, Fox, WildSnake };

struct Visitor
{
    bool active = false;
    VisitorKind kind = VisitorKind::Rabbit;
    std::vector<Cell> path;    // the cells it crosses, in order
    Dir enterFrom = Dir::Down; // the side of the board it comes from (outwards)
    Dir leaveTo = Dir::Up;     // the side it goes to (outwards)
    // Where it is: in cells along the path. Before 0 it is still in the
    // forest (that far from the board), after the last cell it is leaving.
    float pos = 0.0f;
    float approach = 18.0f;    // distance walked in the forest before and after
    float speed = 1.0f;        // cells per second
    float pause = 0.0f;        // stops now and then (sniffing, looking around)
    float timeOnBoard = 0.0f;
    int length = 1;            // cells it covers: the deer and the bear are long
    float blockedFor = 0.0f;   // waiting for the snake to go away
    int turns = 0;             // it turned back (shy animals)

    int last() const { return static_cast<int>(path.size()) - 1; }
    bool onBoard() const { return active && pos > -0.5f && pos < static_cast<float>(last()) + 0.5f; }
    // The cell of its front (the head), -1 when off the board.
    int frontIndex() const;
    bool covers(Cell c) const;
};

// A golden apple, a mouse or a frog: they appear now and then, and do not stay.
// Mice run away from the snake; frogs (only in the rain) hop around.
struct Bonus
{
    bool active = false;
    FoodKind kind = FoodKind::Golden;
    Cell cell;
    Cell from;                 // the mouse's previous cell
    float moveT = 1.0f;        // 0..1 progress of the move from `from` to `cell`
    float age = 0.0f;
    float life = 0.0f;
    float moveTimer = 0.0f;
    Dir facing = Dir::Up;
    // A mouse or a frog: at this age an eagle (an owl at night) comes for
    // it, and gets it, unless a snake is quicker. (< 0: none)
    float huntAt = -1.0f;
    bool hunted = false;

    float timeLeft() const { return life - age; }
};

// Mice and frogs come out of a hole in the ground, and go back into one:
// they do not move meanwhile (seconds).
constexpr float kBurrowTime = 1.4f;

// The eagle: while a mouse or a frog is on the board, it sometimes flies
// over, low. If it passes close enough to one, it dives, seizes it and flies
// away with it. Positions are in cells (x, y as on the board, z in levels).
struct Eagle
{
    enum class State { Cruising, Diving, Leaving };
    bool active = false;
    State state = State::Cruising;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;  // velocity, cells per second
    float cx = 0.0f, cy = 0.0f;             // centre of the board, to know when it is far
    float range = 30.0f;                    // gone beyond this distance
    bool carrying = false;
    FoodKind prey = FoodKind::Mouse;        // what it caught, or dives at
    float time = 0.0f;
    bool owl = false;                       // at night it is an owl (silent, round head)
    bool hunting = false;                   // sent for a given mouse or frog: it steers towards it
    FoodKind target = FoodKind::Mouse;
    bool fromPerch = false;                 // the owl took off from its branch (see Game::setOwlPerch)
};

// A crow: it lands on an apple left alone for a while and pecks at it,
// until nothing is left. A snake coming close scares it away.
struct Crow
{
    enum class State { Arriving, Pecking, Leaving };
    bool active = false;
    State state = State::Arriving;
    float x = 0.0f, y = 0.0f, z = 0.0f;     // in cells, like the eagle
    float vx = 0.0f, vy = 0.0f, vz = 0.0f;
    float cx = 0.0f, cy = 0.0f, range = 30.0f;
    float time = 0.0f;
    Cell apple;                             // the apple it came for
};

// One cell of the snake, with the direction of motion when the snake entered
// it and the direction it leaves it. The renderer uses both to draw a smooth
// path (straight line or quarter circle) through each cell.
struct Segment
{
    Cell cell;
    Dir down = Dir::Sink;    // what the snake lies against in that cell (see Pose)
    Dir in = Dir::Up;
    Dir out = Dir::Up;
};

enum class GameState { Playing, Dying, Won };

struct GameEvents
{
    bool ate = false;
    Cell ateAt;
    FoodKind ateKind = FoodKind::Apple;
    bool bonusSpawned = false;
    FoodKind bonusKind = FoodKind::Golden;
    Cell bonusAt;
    bool bonusGone = false;        // a bonus vanished without being eaten
    FoodKind bonusGoneKind = FoodKind::Golden;
    Cell bonusGoneAt;
    bool turned = false;           // the head entered a cell in a new direction
    bool scorchGone = false;       // a rock left by lightning crumbled away
    Cell scorchGoneAt;
    bool died = false;
    bool won = false;
    bool newBest = false;
    bool reset = false;
    bool visitorComing = false;    // an animal comes out of the forest
    VisitorKind visitorKind = VisitorKind::Rabbit;
    bool hitVisitor = false;       // the snake ran into a deer or a bear
    bool eagleComing = false;
    bool eagleDives = false;
    bool eagleCaught = false;      // it got a mouse or a frog
    Cell eagleCaughtAt;
    bool splash = false;           // a snake steps into a puddle
    Cell splashAt;
    bool visitorEnters = false;    // an animal from the forest steps onto the board
    bool climbStep = false;        // a snake goes one step on a ladder
    bool burrow = false;           // a mouse or a frog goes back into the ground
    Cell burrowAt;
    bool bearAteApple = false;     // a bear passed by the apple, and ate it
    Cell bearAteAt;
    bool foxComing = false;
    bool foxCaught = false;        // the fox got the rabbit
    Cell foxCaughtAt;
    bool crowComing = false;
    bool crowScared = false;
    bool crowAte = false;          // the crow finished the apple
    Cell crowAteAt;
    bool hitHedgehog = false;      // the snake bit a hedgehog
    bool ateRotten = false;        // the apple had gone bad (summer): no point
    bool slide = false;            // a snake slides onto the ice
    bool windfall = false;         // an apple falls from a tree (autumn)
    bool wildSnakeComing = false;  // the wild snake comes out of the forest (rare)
    bool wildSnakeAte = false;     // ... and took the apple
    Cell wildSnakeAteAt;
    bool hitWildSnake = false;     // a snake ran into it
    bool floodRising = false;      // the low ground starts flooding (long storm)
    bool floodGone = false;
    int snake = 0;                 // with two players: which snake ate (or died)
};

// One snake (two in a two players game).
struct SnakeState
{
    std::deque<Segment> trail;     // [0] is the head
    int length = 0;
    int growPending = 0;
    float progress = 0.0f;
    float visualLength = 0.0f;
    uint64_t steps = 0;
    int stepsSinceApple = 0;
    int score = 0;
    bool autopilot = true;
    bool dead = false;
    std::deque<Dir> inputQueue;
    std::deque<int> turnQueue;    // turns to the snake's own left (-1) or right (+1)
    std::vector<Cell> plannedPath;
    AutopilotDecision::Kind plannedKind = AutopilotDecision::Kind::Apple;
};

// The game rules, independent of any rendering.
//
// Timing model: the head moves from the entry edge of its cell to the exit
// edge in 1/speed seconds (`progress` goes from 0 to 1). When it reaches the
// exit edge it enters the next cell: that is when collisions are checked,
// apples are eaten and the direction to leave the new cell is chosen.
class Game
{
public:
    explicit Game(const GameConfig& config = GameConfig(), uint32_t randomSeed = 0);

    void reset();
    void update(float dt);

    // --- controls ---------------------------------------------------------
    void togglePause() { paused_ = !paused_; }
    void setPaused(bool p) { paused_ = p; }
    bool paused() const { return paused_; }

    void setAutopilot(bool on) { setAutopilot(0, on); }
    void setAutopilot(int snake, bool on);
    bool autopilot(int snake = 0) const { return snakes_[static_cast<size_t>(snake)].autopilot; }
    int players() const { return static_cast<int>(snakes_.size()); }

    // When off, the game stays over after a death (or a full board) until
    // reset() is called: the application shows its game over screen.
    void setAutoRestart(bool on) { autoRestart_ = on; }
    bool over() const { return state_ != GameState::Playing; }
    void setBest(int best) { best_ = best; bestAtStart_ = best; }

    // Weather: frogs come out in the rain, the snake is slower in the snow.
    void setRaining(bool r) { raining_ = r; }
    void setSpeedFactor(float f) { speedFactor_ = f; }
    // In winter the bears sleep (and the hedgehogs).
    void setWinter(bool w) { winter_ = w; }
    // The seasons change the rules a little: the cold slows the snake down,
    // the summer heat makes it faster and the apples rot, autumn gusts blow
    // apples off the trees. winter, heat, autumnWind: 0..1.
    void setSeasonRules(float winter, float heat, bool summer, float autumnWind)
    {
        cold_ = winter;
        heat_ = heat;
        summer_ = summer;
        autumnWind_ = autumnWind;
    }
    void setNight(bool n) { night_ = n; }
    void setDaylight(bool d) { daylight_ = d; }
    void setSnowing(bool s) { snowing_ = s; }
    // Freezing cold: the puddles are ice; the snake slides on it.
    void setFreezing(bool f) { freezing_ = f; }
    // A downpour (heavy rain, a storm): if it lasts, the ground level of the
    // 3D maps floods for a while. The snake swims there, slowly; the apple
    // floats and drifts.
    void setDownpour(bool d) { downpour_ = d; }
    // Grown apple trees around the board (the orchard): more windfalls.
    void setOrchard(int matureTrees) { orchard_ = matureTrees; }
    // Lightning strikes the board: a free cell, away from the head, becomes
    // a rock for a while. Returns false when no cell is suitable.
    bool strikeBoard(Cell* where);

    void requestDirection(Dir d) { requestDirection(0, d); }   // manual control
    void requestDirection(int snake, Dir d);
    // Turn to the snake's own left (side -1) or right (+1), wherever it is
    // heading and whatever surface it is on (chase camera controls).
    void requestTurn(int snake, int side);

    // --- state for the renderer -------------------------------------------
    const GameConfig& config() const { return config_; }
    const Board& board() const { return board_; }
    const SnakeState& snake(int k = 0) const { return snakes_[static_cast<size_t>(k)]; }
    const std::deque<Segment>& trail(int k = 0) const { return snake(k).trail; }  // [0] is the head
    int length(int k = 0) const { return snake(k).length; }
    float progress(int k = 0) const { return snake(k).progress; }
    float speed(int k = 0) const;
    float visualLength(int k = 0) const { return snake(k).visualLength; }
    double distanceTravelled(int k = 0) const { return static_cast<double>(snake(k).steps) + snake(k).progress; }
    // Two players: the snake that crashed (-1: none).
    int loser() const { return loser_; }

    Cell apple() const { return apple_; }
    float appleAge() const { return appleAge_; }
    const Bonus& golden() const { return golden_; }
    const Bonus& mouse() const { return mouse_; }
    const Bonus& frog() const { return frog_; }
    const Visitor& visitor() const { return visitor_; }
    const Eagle& eagle() const { return eagle_; }
    const Crow& crow() const { return crow_; }
    const Visitor& fox() const { return fox_; }
    const Bonus& windfall() const { return windfall_; }
    const Bonus& hedgehog() const { return hedgehog_; }
    const Visitor& wildSnake() const { return wild_; }
    // Sends the wild snake now (tests, screenshots); false if impossible.
    bool sendWildSnake();
    // Small fish darting about in the flood (only while the ground level is
    // flooded). The snake may eat them; they flee from it.
    const std::vector<Bonus>& fish() const { return fish_; }
    // Brings the fish into the flood now, as many as allowed (tests,
    // screenshots); returns how many there are. None when not flooded.
    int sendFish();
    // Where the owl sits between its hunts, at night (on a branch of a tree
    // around the board, in the coordinates of the eagle: cells, levels). It
    // takes off from there when it hunts.
    void setOwlPerch(float x, float y, float z)
    {
        perch_ = true;
        perchX_ = x;
        perchY_ = y;
        perchZ_ = z;
    }
    void clearOwlPerch() { perch_ = false; }
    // The flood: 0 dry .. 1 the ground level under water.
    float flood() const { return flood_; }
    // Floods the ground level at once (tests, screenshots); it stays as long
    // as the downpour lasts.
    void floodNow() { flood_ = 1.0f; downpourTime_ = 60.0f; }
    bool flooded(Cell c) const
    {
        return flood_ > 0.35f && c.z == 0 && board_.insideXY(c) && board_.level(c.x, c.y) == 0;
    }
    // Hungry: no food for a long while; it goes a little faster.
    bool hungry(int k = 0) const { return snake(k).stepsSinceApple > 70; }
    // The hedgehog rolls into a ball when a snake comes close (and stays put).
    bool hedgehogCurled() const;
    // Summer: how rotten the apple is (0 fresh .. 1 rotten, worth nothing).
    float appleRot() const;
    // How much of the apple the crow has eaten (0..1).
    float appleBitten() const { return appleBite_; }
    bool frozen() const { return freezing_ && water_ > 0.05f; }
    bool onIce(Cell c) const { return frozen() && inHollow(c); }
    // Sends a crow to the apple (tests, screenshots).
    bool sendCrow();
    // Puddles after the rain, on the ground level: how deep the water is on
    // column x, y (0 dry .. 1). In a puddle the snake is slower.
    float puddle(int x, int y) const;
    bool inPuddle(Cell c) const { return inHollow(c) || flooded(c); }
    bool inHollow(Cell c) const { return c.z == 0 && board_.insideXY(c) && board_.level(c.x, c.y) == 0 && puddle(c.x, c.y) > 0.3f; }
    // Sends the eagle now (tests, screenshots); false without a mouse or a frog.
    bool sendEagle(const Bonus* target = nullptr);
    // Brings a golden apple, a mouse or a frog now (tests, screenshots).
    bool sendBonus(FoodKind kind);
    // Starts an animal crossing now (tests, screenshots); false if impossible.
    bool sendVisitor(VisitorKind kind);
    struct Scorch { Cell cell; float timeLeft; };
    const std::vector<Scorch>& scorched() const { return scorched_; }
    const std::vector<Cell>& obstacles() const { return obstacles_; }
    // Fly agarics: like the rocks, deadly to run into.
    const std::vector<Cell>& mushrooms() const { return mushrooms_; }
    bool isObstacle(Cell c) const { return inside(c) && blocked_[static_cast<size_t>(index(c))] != 0; }
    int applesEaten() const { return eaten_; }

    int score(int k = 0) const { return snake(k).score; }
    int best() const { return best_; }
    GameState state() const { return state_; }
    float stateTime() const { return stateTime_; }
    float timeSinceReset() const { return sinceReset_; }

    const std::vector<Cell>& plannedPath(int k = 0) const { return snake(k).plannedPath; }
    AutopilotDecision::Kind plannedKind(int k = 0) const { return snake(k).plannedKind; }

    bool isOccupied(Cell c) const;
    GameEvents takeEvents();

    // Consistency checks used by the self test.
    bool checkInvariants(std::string* why) const;

private:
    void advance();
    void die();
    bool spawnApple();
    void placeObstacles();
    bool freeForItem(Cell c) const;
    bool randomFreeCell(Cell* out, bool openTopOnly = false);
    void maybeSpawnBonus();
    void updateBonuses(float dt);
    void moveCritter(Bonus& b);
    void updateVisitor(Visitor& v, float dt);
    void updateCrow(float dt);
    void updateEagle(float dt);
    // The highest level under (x, y) and ahead of it along (dx, dy), up to
    // `reach` cells (birds' coordinates: cells, the centre of a cell at +0.5).
    float groundTop(float x, float y, float dx, float dy, float reach) const;
    // A bird never flies into a raised level: where its step from (px, py,
    // pz) to (x, y, z) would take it below the ground under it or just ahead,
    // it rises first, only creeping forward meanwhile.
    void clearGround(float px, float py, float pz, float& x, float& y, float& z, float dt, float reach) const;
    bool visitorAt(Cell c) const
    {
        return (visitor_.active && visitor_.covers(c)) || (fox_.active && fox_.covers(c)) || (wild_.active && wild_.covers(c));
    }
    // A deer, a bear, a fox or the wild snake there (deadly).
    bool bigAnimalAt(Cell c) const
    {
        return (visitor_.active && visitor_.kind != VisitorKind::Rabbit && visitor_.covers(c)) || (fox_.active && fox_.covers(c))
            || (wild_.active && wild_.covers(c));
    }
    bool groundRect(int* x0, int* x1, int* y0, int* y1) const;
    bool pathAcross(Cell from, Cell to, int x0, int x1, int y0, int y1, const std::vector<uint8_t>* avoid, std::vector<Cell>* out);
    void updateFlood(float dt);
    void updateFish(float dt);
    bool spawnFish();
    void moveFish(Bonus& f);
    bool fishAt(Cell c) const;
    int headDistance(Cell c) const;
    Dir decideDirection();
    int index(Cell c) const { return board_.id(c); }
    bool inside(Cell c) const { return board_.id(c) >= 0; }
    uint8_t& occ(Cell c) { return occupied_[static_cast<size_t>(index(c))]; }
    uint8_t& blk(Cell c) { return blocked_[static_cast<size_t>(index(c))]; }
    uint8_t occ(Cell c) const { return occupied_[static_cast<size_t>(index(c))]; }
    uint8_t blk(Cell c) const { return blocked_[static_cast<size_t>(index(c))]; }
    static Pose poseOf(const Segment& s) { return Pose{ s.cell, s.down, s.out }; }
    SnakeState& S() { return snakes_[static_cast<size_t>(cur_)]; }
    const SnakeState& S() const { return snakes_[static_cast<size_t>(cur_)]; }
    // Is c where the head of some snake goes next?
    bool aheadOfAHead(Cell c) const;

    GameConfig config_;
    Board board_;
    std::mt19937 rng_;
    Autopilot pilot_;

    std::vector<SnakeState> snakes_;
    int cur_ = 0;                  // the snake being moved
    int loser_ = -1;
    std::vector<uint8_t> occupied_;   // 0 free, else the number of the snake (1 or 2)

    Cell apple_;
    float appleAge_ = 0.0f;
    Bonus golden_;
    Bonus mouse_;
    Bonus frog_;
    Visitor visitor_;
    Visitor fox_;
    Visitor wild_;
    float wildTimer_ = 400.0f;
    float flood_ = 0.0f;
    float downpourTime_ = 0.0f;
    bool downpour_ = false;
    float driftTimer_ = 3.0f;
    std::vector<Bonus> fish_;
    float fishTimer_ = 2.0f;
    bool perch_ = false;
    float perchX_ = 0.0f, perchY_ = 0.0f, perchZ_ = 0.0f;
    int orchard_ = 0;
    Bonus windfall_;
    Bonus hedgehog_;
    Crow crow_;
    float crowTimer_ = 15.0f;
    float hedgehogTimer_ = 40.0f;
    float appleBite_ = 0.0f;
    float cold_ = 0.0f, heat_ = 0.0f, autumnWind_ = 0.0f;
    bool summer_ = false, night_ = false, daylight_ = true, snowing_ = false, freezing_ = false;
    Eagle eagle_;
    std::vector<float> basin_;     // per column: 0 bottom of a hollow .. 1 rim, more: dry ground
    float water_ = 0.0f;           // 0 .. 1.2: how full the hollows are
    float eagleTimer_ = 8.0f;
    float visitorTimer_ = 20.0f;
    bool winter_ = false;
    std::vector<Scorch> scorched_;
    bool raining_ = false;
    float speedFactor_ = 1.0f;
    std::vector<Cell> obstacles_;
    std::vector<Cell> mushrooms_;
    std::vector<uint8_t> blocked_;
    int eaten_ = 0;

    int best_ = 0;
    int bestAtStart_ = 0;
    GameState state_ = GameState::Playing;
    float stateTime_ = 0.0f;
    float sinceReset_ = 0.0f;

    bool paused_ = false;
    bool autoRestart_ = true;

    GameEvents events_;
};

} // namespace snake
