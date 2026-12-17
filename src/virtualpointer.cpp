#include "virtualpointer.h"

#include <cmath>
#include <cstring>
#include <wayland-client.h>

#include "wlr-virtual-pointer-unstable-v1-client.h"

namespace {

void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    auto *self = static_cast<VirtualPointer *>(data);
    if (std::strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0)
        self->manager = static_cast<zwlr_virtual_pointer_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, std::min(version, 1u)));
    else if (std::strcmp(interface, wl_seat_interface.name) == 0 && !self->seat)
        self->seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
}

void globalRemove(void *, wl_registry *, uint32_t) {}

const wl_registry_listener registryListener = {global, globalRemove};

} // namespace

VirtualPointer::~VirtualPointer() { disconnect(); }

bool VirtualPointer::connect(const QString &display, QString *error) {
    disconnect();
    const QByteArray name = display.toLocal8Bit();
    m_display = wl_display_connect(display.isEmpty() ? nullptr : name.constData());
    if (!m_display) {
        *error = QString("can't connect to Wayland display %1").arg(display.isEmpty() ? "(default)" : display);
        return false;
    }
    m_registry = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registry, &registryListener, this);
    wl_display_roundtrip(m_display);
    if (!manager) {
        *error = QString("Wayland display %1 offers no virtual pointer").arg(display);
        disconnect();
        return false;
    }
    m_pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(manager, seat);
    wl_display_roundtrip(m_display);
    m_clock.start();
    return true;
}

unsigned VirtualPointer::now() { return unsigned(m_clock.elapsed()); }

void VirtualPointer::flush() { wl_display_flush(m_display); }

void VirtualPointer::moveTo(const QPointF &point, const QRect &layout) {
    if (!m_pointer || layout.isEmpty())
        return;
    const auto x = unsigned(std::clamp<qreal>(std::lround(point.x() - layout.x()), 0, layout.width() - 1));
    const auto y = unsigned(std::clamp<qreal>(std::lround(point.y() - layout.y()), 0, layout.height() - 1));
    zwlr_virtual_pointer_v1_motion_absolute(m_pointer, now(), x, y, unsigned(layout.width()), unsigned(layout.height()));
    zwlr_virtual_pointer_v1_frame(m_pointer);
    flush();
}

void VirtualPointer::setButton(unsigned button, bool pressed) {
    if (!m_pointer)
        return;
    m_pressed = pressed ? button : 0;
    zwlr_virtual_pointer_v1_button(m_pointer, now(), button,
                                   pressed ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(m_pointer);
    flush();
}

void VirtualPointer::scroll(int steps, bool horizontal) {
    if (!m_pointer)
        return;
    const auto axis = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;
    zwlr_virtual_pointer_v1_axis_source(m_pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
    zwlr_virtual_pointer_v1_axis_discrete(m_pointer, now(), axis, wl_fixed_from_int(steps * 15), steps);
    zwlr_virtual_pointer_v1_frame(m_pointer);
    flush();
}

void VirtualPointer::disconnect() {
    if (m_pressed)
        setButton(m_pressed, false);
    if (m_pointer)
        zwlr_virtual_pointer_v1_destroy(m_pointer);
    if (manager)
        zwlr_virtual_pointer_manager_v1_destroy(manager);
    if (seat)
        wl_seat_destroy(seat);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_display) {
        wl_display_flush(m_display);
        wl_display_disconnect(m_display);
    }
    m_pointer = nullptr;
    manager = nullptr;
    seat = nullptr;
    m_registry = nullptr;
    m_display = nullptr;
}
