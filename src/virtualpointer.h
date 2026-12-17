#pragma once

#include <QElapsedTimer>
#include <QPointF>
#include <QRect>
#include <QString>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct zwlr_virtual_pointer_manager_v1;
struct zwlr_virtual_pointer_v1;

// A pointer the agent moves and clicks with, through the wlroots virtual
// pointer protocol on its own connection to a Wayland display: Hyprland's for
// the user's screen, or an agent desktop's nested sway.
class VirtualPointer {
public:
    // Linux input button codes, as wl_pointer uses them.
    static constexpr unsigned left = 0x110;
    static constexpr unsigned right = 0x111;

    VirtualPointer() = default;
    ~VirtualPointer();
    VirtualPointer(const VirtualPointer &) = delete;
    VirtualPointer &operator=(const VirtualPointer &) = delete;

    // Connects to the named display (wayland-1), or WAYLAND_DISPLAY when empty.
    bool connect(const QString &display, QString *error);
    bool connected() const { return m_pointer != nullptr; }

    // Moves to a point in global coordinates; `layout` is the bounding box of
    // every output, which absolute motion is measured against.
    void moveTo(const QPointF &point, const QRect &layout);
    void setButton(unsigned button, bool pressed);

    void scroll(int steps, bool horizontal);
    void disconnect();

    // Registry callbacks need to reach these.
    wl_seat *seat = nullptr;
    zwlr_virtual_pointer_manager_v1 *manager = nullptr;

private:
    unsigned now();
    void flush();

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    zwlr_virtual_pointer_v1 *m_pointer = nullptr;
    QElapsedTimer m_clock;
    unsigned m_pressed = 0;
};
