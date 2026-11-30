import QtQuick
import QtQuick.Controls.Basic

StyledScrollBar {
    required property ScrollView viewport
    // 页面的附加滚动条固定在自身视口，切页后仍与内容保持同步。
    parent: viewport
    x: viewport.mirrored ? 0 : viewport.width - width
    y: viewport.topPadding
    height: viewport.availableHeight
}
