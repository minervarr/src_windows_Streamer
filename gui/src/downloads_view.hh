#pragma once
// Downloads screen — pure drawing of presenter::QueueSnapshot (the queue itself lives in src_Streamer).
#include <vector>

#include "canvas.hh"
#include "download_queue.hh"
#include "views.hh"   // Hit

namespace gui {

enum DownloadsAction : int {
    ActDlClearFinished = 1,
    ActDlOpenFolder,
    ActDlRetryBase = 100,      // + job index
    ActDlOpenJobBase = 1000,   // + job index
};

void draw_downloads(Canvas& c, const Rect& area, const presenter::QueueSnapshot& snap, float rowH,
                    int hoveredAction, bool pointerDown, std::vector<Hit>& hits);

} // namespace gui
