#pragma once
// Page-local obstacles and the shared section composer. No document text is owned here.
#include "core/page_view.hpp"

namespace ep {
std::vector<FrameObstacle> page_frames(const ViewPage&, const Document&, const Layout&);
// The same section rules are used for the initial page and for trials with obstacles.
// `only_frames` leaves out the lines of plain sections: enough to learn which frames the page holds.
void compose_sections(ViewPage&, const Document&, const Layout&, const std::vector<FrameObstacle>&,
                      size_t limit, bool only_frames = false);
}
