#pragma once

#include <QDragEnterEvent>
#include <type_traits>

namespace editor_test {

// Prefer the floating-point overload when available. Older Qt 6 releases
// accept only QPoint for drag entry, even though drop already uses QPointF.
inline QDragEnterEvent dragEnter(QPoint position, Qt::DropAction action, const QMimeData* data)
{
    using Point = std::conditional_t<std::is_constructible_v<QDragEnterEvent,
        QPointF, Qt::DropActions, const QMimeData*, Qt::MouseButtons, Qt::KeyboardModifiers>, QPointF, QPoint>;
    return QDragEnterEvent(Point(position), action, data, Qt::LeftButton, Qt::NoModifier);
}

} // namespace editor_test
