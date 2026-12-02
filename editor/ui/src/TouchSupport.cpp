// Touch screens (Android, or --mobile on a desktop): a long press acts as a right click
// (context menus), a vertical finger drag scrolls the panel under the finger. Pinch and
// two-finger gestures of the scene view are in ViewportPanel.
#include <cmath>

#include <imgui.h>
#include <imgui_internal.h>

#include "agr/editor/ui/Panels.hpp"

namespace agr::editor {

void TouchSupport::update() {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiContext& g = *GImGui;
    const float unit = ImGui::GetFontSize() / 15.0f;  // follows the UI scale
    // Right click injected over the next two frames (events are processed by NewFrame).
    if (m_rightPhase == 1) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        m_rightPhase = 2;
        return;
    }
    if (m_rightPhase == 2) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Right, false);
        m_rightPhase = 0;
        return;
    }
    // A tap that turned into a swipe must not click what is under the finger when it lifts:
    // the editor may run few frames per second on a phone (power saving), so the whole swipe can
    // sit in the event queue of one frame. Scan it: once the finger moved far enough since it went
    // down, move the pointer away right before the release, so nothing is hovered when it ends.
    {
        ImVector<ImGuiInputEvent>& q = g.InputEventsQueue;
        const float threshold = 14.0f * unit;
        // Called after NewFrame: this frame's press may already be consumed, and the rest of the
        // gesture still queued (ImGui hands out one button change per frame).
        if (io.MouseClicked[ImGuiMouseButton_Left]) {
            m_fingerDown = true;
            m_swiped = false;
            m_downPos = io.MouseClickedPos[ImGuiMouseButton_Left];
            m_lastPos = io.MousePos;
        }
        if (m_fingerDown && io.MouseDown[ImGuiMouseButton_Left] && !m_swiped) {
            const float dx = io.MousePos.x - m_downPos.x, dy = io.MousePos.y - m_downPos.y;
            m_swiped = std::sqrt(dx * dx + dy * dy) > threshold;
        }
        for (int i = 0; i < q.Size; ++i) {
            ImGuiInputEvent& ev = q[i];
            if (ev.Type == ImGuiInputEventType_MousePos) {
                m_lastPos = {ev.MousePos.PosX, ev.MousePos.PosY};
                if (m_fingerDown && !m_swiped) {
                    const float dx = m_lastPos.x - m_downPos.x, dy = m_lastPos.y - m_downPos.y;
                    m_swiped = std::sqrt(dx * dx + dy * dy) > threshold;
                }
            } else if (ev.Type == ImGuiInputEventType_MouseButton && ev.MouseButton.Button == ImGuiMouseButton_Left) {
                if (ev.MouseButton.Down) {
                    m_fingerDown = true;
                    m_swiped = false;
                    m_downPos = m_lastPos;
                } else {
                    if (m_fingerDown && (m_swiped || m_scrolling)) {
                        ImGuiInputEvent away = {};
                        away.Type = ImGuiInputEventType_MousePos;
                        away.Source = ev.Source;
                        away.EventId = ev.EventId;
                        away.MousePos.PosX = -FLT_MAX;
                        away.MousePos.PosY = -FLT_MAX;
                        away.MousePos.MouseSource = ev.MouseButton.MouseSource;
                        q.insert(q.Data + i, away);
                        ++i;  // the release itself
                        ++swipesCancelled;
                    }
                    m_fingerDown = m_swiped = false;
                }
            }
        }
    }
    if (!io.MouseDown[ImGuiMouseButton_Left]) {
        m_longPressed = m_scrolling = false;
        m_scrollWindow = nullptr;
        return;
    }
    const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f);
    const float moved = std::sqrt(drag.x * drag.x + drag.y * drag.y);
    if (!m_longPressed && !m_scrolling && io.MouseDownDuration[ImGuiMouseButton_Left] > longPressSeconds && moved < 10.0f * unit) {
        m_longPressed = true;
        ImGui::ClearActiveID();  // the held item is not clicked
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        m_rightPhase = 1;
        ++longPresses;
        return;
    }
    if (!m_scrolling && !m_longPressed && moved > 14.0f * unit && std::fabs(drag.y) > 1.5f * std::fabs(drag.x)) {
        ImGuiWindow* w = g.HoveredWindow;  // the nearest scrollable window under the finger
        while (w && w->ScrollMax.y <= 0.0f && (w->Flags & ImGuiWindowFlags_ChildWindow) && w->ParentWindow) w = w->ParentWindow;
        if (w && w->ScrollMax.y > 0.0f) {
            m_scrolling = true;
            m_scrollWindow = w;
        }
    }
    if (m_scrolling && m_scrollWindow) {
        ImGui::ClearActiveID();  // no click, no drag & drop: the list scrolls
        ImGui::SetScrollY(m_scrollWindow, m_scrollWindow->Scroll.y - io.MouseDelta.y);
    }
}

void applyTouchStyle(float uiScale) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.ScrollbarSize = 22.0f * uiScale;
    s.GrabMinSize = 18.0f * uiScale;
    s.FramePadding.y = std::max(s.FramePadding.y, 7.0f * uiScale);
    s.ItemSpacing.y = std::max(s.ItemSpacing.y, 8.0f * uiScale);
    s.TouchExtraPadding = {5.0f * uiScale, 5.0f * uiScale};
}

} // namespace agr::editor
