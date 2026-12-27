#include "downloads_view.hh"

#include <algorithm>
#include <cstdio>

#include "selection_summary.hh"
#include "text_compat.hh"
#include "text_util.hh"
#include "theme.hh"
#include "ui_text.hh"

namespace gui {

namespace {
theme::ButtonState btnState(int hovered, bool down, int action) {
    const bool h = hovered == action;
    return {h, h && down, false};
}
} // namespace

void draw_downloads(Canvas& c, const Rect& area, const presenter::QueueSnapshot& snap, float rowH,
                    int hoveredAction, bool pointerDown, std::vector<Hit>& hits) {
    using presenter::JobStatus;
    textOf(c).text(ui::text(ui::Text::NavDownloads), area.x, area.y, rowH * 0.7f, theme::kText);
    const float bh = rowH * 1.0f, bw = rowH * 4.2f;
    Rect clr = {area.x + area.w - bw, area.y, bw, bh};
    Rect opn = {clr.x - bw - theme::gap(rowH), area.y, bw, bh};
    theme::button(c, opn.x, opn.y, opn.w, opn.h, ui::text(ui::Text::OpenFolder), theme::ButtonKind::Secondary,
                  btnState(hoveredAction, pointerDown, ActDlOpenFolder), bh * 0.2f);
    theme::button(c, clr.x, clr.y, clr.w, clr.h, ui::text(ui::Text::ClearFinished), theme::ButtonKind::Secondary,
                  btnState(hoveredAction, pointerDown, ActDlClearFinished), bh * 0.2f);
    hits.push_back({opn, ActDlOpenFolder});
    hits.push_back({clr, ActDlClearFinished});

    float y = area.y + rowH * 1.5f;
    if (snap.jobs.empty()) {
        textOf(c).text(ui::text(ui::Text::NothingDownloading), area.x, y, rowH * 0.42f, theme::kDim);
        return;
    }
    char head[96];
    std::snprintf(head, sizeof head, "%d %s \xC2\xB7 %d %s \xC2\xB7 %d %s", snap.running + snap.waiting,
                  ui::text(ui::Text::Waiting), snap.done, ui::text(ui::Text::Done), snap.failed,
                  ui::text(ui::Text::FailedLabel));
    textOf(c).text(head, area.x, y, rowH * 0.36f, theme::kDim);
    y += rowH * 0.7f;
    // One overall bar, then a row per job.
    c.rect(area.x, y, area.w, rowH * 0.18f, theme::kPanel, rowH * 0.09f);
    c.rect(area.x, y, area.w * static_cast<float>(snap.fraction()), rowH * 0.18f, theme::kAccent, rowH * 0.09f);
    y += rowH * 0.6f;

    const float rh = rowH * 1.15f;
    // APA-style list: rule above the header, rule under it, rule under the last row; no vertical lines.
    const float rule = std::max(1.0f, rowH * 0.035f), hh = rowH * 0.9f;
    c.rect(area.x, y, area.w, rule * 1.5f, theme::kText);
    textOf(c).textStyled("Status", area.x + theme::textSmall(rowH), y + (hh - theme::textBody(rowH)) * 0.5f, theme::textBody(rowH), theme::kText, FontStyle::Bold);
    textOf(c).textStyled("Title", area.x + rowH * 3.4f, y + (hh - theme::textBody(rowH)) * 0.5f, theme::textBody(rowH), theme::kText, FontStyle::Bold);
    c.rect(area.x, y + hh - rule, area.w, rule, theme::kText);
    y += hh;
    const float tableEnd = y;
    (void)tableEnd;
    for (size_t i = 0; i < snap.jobs.size() && y + rh <= area.y + area.h; ++i) {
        const auto& j = snap.jobs[i];
        const char* st = j.status == JobStatus::Running ? ui::text(ui::Text::Downloading)
                       : j.status == JobStatus::Waiting ? ui::text(ui::Text::Waiting)
                       : j.status == JobStatus::Done    ? ui::text(ui::Text::Done)
                                                        : ui::text(ui::Text::FailedLabel);
        const Color col = j.status == JobStatus::Failed ? theme::kDanger
                        : j.status == JobStatus::Done   ? theme::kAccent : theme::kText;
        textOf(c).text(st, area.x + theme::textSmall(rowH), y + rh * 0.2f, theme::textBody(rowH), col);
        const float tx = area.x + rowH * 3.4f;
        textOf(c).text(truncateToWidth(c, j.item.title, area.w - rowH * 7.6f, theme::textBody(rowH), FontStyle::Roman), tx,
                       y + rh * 0.16f, rowH * 0.4f, theme::kText);
        if (j.status == JobStatus::Running && snap.progress.total_bytes > 0) {
            const float f = std::min(1.0f, static_cast<float>(snap.progress.bytes) / static_cast<float>(snap.progress.total_bytes));
            c.rect(tx, y + rh * 0.72f, area.w - rowH * 7.6f, rowH * 0.12f, theme::kTrack, rowH * 0.06f);
            c.rect(tx, y + rh * 0.72f, (area.w - rowH * 7.6f) * f, rowH * 0.12f, theme::kAccent, rowH * 0.06f);
        } else if (j.status == JobStatus::Failed && !j.error.empty()) {
            textOf(c).text(truncateToWidth(c, j.error, area.w - rowH * 7.6f, theme::textSmall(rowH), FontStyle::Roman), tx,
                           y + rh * 0.6f, theme::gap(rowH), theme::kDanger);
        }
        if (j.status == JobStatus::Failed || j.status == JobStatus::Done) {
            const bool retry = j.status == JobStatus::Failed;
            const int action = retry ? ActDlRetryBase + static_cast<int>(i) : ActDlOpenJobBase + static_cast<int>(i);
            Rect b = {area.x + area.w - rowH * 3.6f, y + rh * 0.15f, rowH * 3.3f, rh * 0.7f};
            theme::button(c, b.x, b.y, b.w, b.h, retry ? ui::text(ui::Text::Retry) : ui::text(ui::Text::OpenFolder),
                          theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, action), b.h * 0.2f);
            hits.push_back({b, action});
        }
        y += rh;
    }
    c.rect(area.x, y - rule * 0.5f, area.w, rule * 1.5f, theme::kText);
}

} // namespace gui
