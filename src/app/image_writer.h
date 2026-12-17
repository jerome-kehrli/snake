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
#include <string>
#include <vector>

namespace app {

// Writes an RGB image as an (uncompressed) PNG file. `rgb` is stored bottom
// row first, as returned by glReadPixels.
bool writePng(const std::string& path, int width, int height, const std::vector<uint8_t>& rgb);

} // namespace app
