// ============================================================================
//
// Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
//
// You may distribute this code under the terms of the GNU LGPL license
// (http://www.gnu.org/licenses/lgpl.html).
//
// ============================================================================


// GPU time per rendering pass, for `snake --screenshot x.png --bench N
// --profile`. Off, it costs nothing: one test of a flag per pass.
//
//     { GpuProfile::Scope p("shadow maps"); ... draw ... }
//
// The passes must not overlap (OpenGL timer queries cannot be nested); the
// time between them is not counted.

#pragma once

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "render/gl.h"

namespace render {

class GpuProfile
{
public:
    static GpuProfile& get()
    {
        static GpuProfile p;
        return p;
    }

    bool on = false;

    void begin(const char* name)
    {
        if (!on) return;
        end();
        GLuint q = 0;
        if (free_.empty()) {
            glGenQueries(1, &q);
        } else {
            q = free_.back();
            free_.pop_back();
        }
        glBeginQuery(GL_TIME_ELAPSED, q);
        pending_.push_back({ name, q });
        open_ = true;
    }
    void end()
    {
        if (!on || !open_) return;
        glEndQuery(GL_TIME_ELAPSED);
        open_ = false;
    }
    // After a frame: waits for the results and adds them up.
    void frameDone()
    {
        if (!on) return;
        end();
        for (const Pending& p : pending_) {
            GLuint64 ns = 0;
            glGetQueryObjectui64v(p.query, 0x8866 /* GL_QUERY_RESULT */, &ns);
            if (total_.find(p.name) == total_.end()) order_.push_back(p.name);
            total_[p.name] += static_cast<double>(ns) * 1e-6;
            free_.push_back(p.query);
        }
        pending_.clear();
    }
    void print(int frames) const
    {
        double sum = 0.0;
        for (const std::string& n : order_) sum += total_.at(n);
        std::printf("GPU time per pass (ms per frame):\n");
        for (const std::string& n : order_)
            std::printf("  %-24s %6.3f  %4.1f %%\n", n.c_str(), total_.at(n) / frames, 100.0 * total_.at(n) / sum);
        std::printf("  %-24s %6.3f\n", "(all passes)", sum / frames);
    }

    struct Scope
    {
        explicit Scope(const char* name) { GpuProfile::get().begin(name); }
        ~Scope() { GpuProfile::get().end(); }
    };

private:
    struct Pending
    {
        const char* name;
        GLuint query;
    };
    std::vector<Pending> pending_;
    std::vector<GLuint> free_;
    std::map<std::string, double> total_;
    std::vector<std::string> order_;
    bool open_ = false;
};

} // namespace render
