import QtQuick
import QtQuick.Controls.Basic

Popup {
    modal: true
    focus: true
    padding: 24
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    background: Rectangle {
        radius: 18
        color: Theme.c("#fcfaff")
        border.color: Theme.c("#ded3ef")
        antialiasing: true
    }
    Overlay.modal: Rectangle { color: "#40302748" }
}
