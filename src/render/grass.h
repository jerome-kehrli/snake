// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


#pragma once

#include <vector>

#include <glm/glm.hpp>

#include "game/game.h"
#include "render/gl.h"
#include "render/snake_path.h"

namespace render {

class Shader;

// Blades of grass, drawn with instancing: short ones on the board, taller
// ones in the meadow around it. They bend with the wind and are pressed down
// where the snake went (see Trail).
class Grass
{
public:
    Grass() = default;
    ~Grass();
    Grass(const Grass&) = delete;
    Grass& operator=(const Grass&) = delete;

    // `density` 0..1 scales the number of blades. `rocks` holds x, y and the
    // radius of the rocks around the board: no grass grows under them.
    void build(const snake::Board& board, float density, const std::vector<glm::vec3>& rocks);
    // Only the parts of the meadow in view (viewProj) are drawn.
    void draw(const glm::mat4& viewProj) const;
    int bladeCount() const { return count_; }

private:
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    int count_ = 0;
    // The blades are grouped by tiles of ground, to skip those out of view.
    struct Tile
    {
        int first = 0;
        int count = 0;
        glm::vec3 lo{ 0.0f };
        glm::vec3 hi{ 0.0f };
    };
    std::vector<Tile> tiles_;
    void bindFrom(int first) const;
};

// Where the snake went through the grass, as a texture over the board:
// 1 = just pressed down, slowly going back to 0.
class Trail
{
public:
    Trail() = default;
    ~Trail();
    Trail(const Trail&) = delete;
    Trail& operator=(const Trail&) = delete;

    void init(const snake::GameConfig& config);
    void clear();
    void update(float dt, const SnakePath& path, const BodyStyle& style);
    void bind(int unit) const;

private:
    static constexpr int kTexelsPerCell = 16;
    snake::GameConfig config_;
    GLuint texture_ = 0;
    int width_ = 0;
    int height_ = 0;
    std::vector<float> values_;
    std::vector<unsigned char> bytes_;
};

} // namespace render
