#pragma once

#include "AppIcon.h"
#include "AppSettings.h"
#include <QRegularExpression>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QMessageBox>
#include <QColorDialog>
#include <QTableView>
#include <QHeaderView>

namespace FrameLab {
// 统一剩余业务弹窗的视觉，不改变 exec()、校验、凭据存储或业务信号。
inline void polishSecondaryDialog(QDialog* dialog)
{
    if (!dialog || dialog->property("secondaryPolished").toBool()) return;
    dialog->setProperty("secondaryPolished", true);
    dialog->setWindowIcon(appIcon());
    dialog->setStyleSheet(dialog->styleSheet() + QStringLiteral(R"QSS(
QDialog { background: #f5f3f9; color: #3d2d53; }
QLabel { color: #635474; font-family: 'Microsoft YaHei UI'; font-size: 13px; }
QLabel[dialogHeading="true"] { color: #392551; font-size: 23px; font-weight: 700; padding: 2px 0 8px; }
QLabel[dialogHint="true"] { color: #705b82; font-size: 13px; padding-bottom: 12px; }
QLineEdit, QComboBox, QSpinBox, QKeySequenceEdit, QPlainTextEdit, QTextEdit {
 background: white; color: #483558; border: 1px solid #ded3ed; border-radius: 9px;
 padding: 9px; selection-background-color: #e6daf8; selection-color: #523977;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus { border-color: #9b79d0; }
QPushButton { background: white; color: #67448e; border: 1px solid #d8c9e9; border-radius: 9px; padding: 9px 18px; min-height: 20px; }
QPushButton:hover { background: #efe7fc; border-color: #a584d4; }
QPushButton:pressed { background: #e5d8f8; }
QPushButton:disabled { color: #b5a8c1; background: #f1edf5; }
QPushButton[primary="true"] { background: #8460c8; color: white; border-color: #7954bd; }
QCheckBox { spacing: 9px; padding: 4px 0; color: #655274; }
QCheckBox::indicator { width: 17px; height: 17px; border-radius: 5px; border: 1px solid #c2acd9; background: white; }
QCheckBox::indicator:checked { background: #8862cc; image: url(:/ui/icons/check.svg); }
QTableView, QListView { border: 1px solid #e5dcef; border-radius: 12px; background: white; alternate-background-color: #fbf9fe; color: #4a385f; gridline-color: #eee8f4; }
QTableView::item, QListView::item { padding: 8px; }
QTableView::item:selected, QListView::item:selected { background: #eee4fb; color: #644292; }
QHeaderView::section { background: #f3eef9; color: #89769e; border: none; padding: 12px 9px; }
QScrollArea { border: none; background: transparent; }
QScrollArea > QWidget > QWidget { background: white; }
QScrollBar:vertical { background: transparent; width: 8px; }
QScrollBar::handle:vertical { background: #d2c4e4; border-radius: 4px; min-height: 30px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QComboBox QAbstractItemView { padding: 6px; background: white; border: 1px solid #d8c9e9; selection-background-color: #eee4fb; }
)QSS"));
    const bool standard = qobject_cast<QMessageBox*>(dialog) || qobject_cast<QColorDialog*>(dialog);
    if (!standard && dialog->layout()) {
        dialog->layout()->setContentsMargins(24, 22, 24, 22);
        dialog->layout()->setSpacing(14);
        auto* heading = new QLabel(dialog->windowTitle().section(" · ", 0, 0), dialog);
        heading->setProperty("dialogHeading", true);
        heading->setTextFormat(Qt::PlainText);
        if (auto* box = qobject_cast<QVBoxLayout*>(dialog->layout())) {
            auto* first = box->count() && box->itemAt(0)->widget() ? qobject_cast<QLabel*>(box->itemAt(0)->widget()) : nullptr;
            if (first && first->text() == heading->text()) { first->setProperty("dialogHeading", true); delete heading; }
            else box->insertWidget(0, heading);
        }
        else if (auto* form = qobject_cast<QFormLayout*>(dialog->layout())) form->insertRow(0, heading);
        else delete heading;
    }
    for (auto* box : dialog->findChildren<QDialogButtonBox*>()) {
        const QList<QPair<QDialogButtonBox::StandardButton, QString>> names{
            {QDialogButtonBox::Close, "关闭"}, {QDialogButtonBox::Cancel, "取消"},
            {QDialogButtonBox::Ok, "确认"}, {QDialogButtonBox::Save, "保存"}};
        for (const auto& name : names) if (auto* button = box->button(name.first)) {
            // 自定义的“确认上传”等动作含义不能被统一翻译覆盖。
            const QString original = button->text().remove('&');
            if (original == "Close" || original == "Cancel" || original == "OK" || original == "Save"
                || original == "关闭" || original == "取消" || original == "确定" || original == "保存")
                button->setText(name.second);
            if (name.first == QDialogButtonBox::Ok || name.first == QDialogButtonBox::Save)
                button->setProperty("primary", true);
        }
    }
    for (auto* table : dialog->findChildren<QTableView*>()) table->setAlternatingRowColors(true);
}
inline void applySecondaryTheme(QDialog* dialog, AppSettings* settings)
{
    if(!dialog || !settings) return;
    if(!dialog->property("originalThemeStyle").isValid()) dialog->setProperty("originalThemeStyle",dialog->styleSheet());
    const QString original=dialog->property("originalThemeStyle").toString();
    QString themed; qsizetype offset=0;
    QRegularExpression re("(#[0-9a-fA-F]{6}\\b|\\bwhite\\b)");
    auto matches=re.globalMatch(original);
    while(matches.hasNext()) {
        auto match=matches.next(); themed+=original.mid(offset,match.capturedStart()-offset);
        const auto prefix=original.mid(qMax<qsizetype>(0,match.capturedStart()-32),qMin<qsizetype>(32,match.capturedStart()));
        const bool ink=QRegularExpression("(?:^|[;{])\\s*color:\\s*$").match(prefix).hasMatch();
        themed+=settings->themeColor(match.captured(),ink,settings->darkMode(),settings->accentColor()).name();
        offset=match.capturedEnd();
    }
    themed+=original.mid(offset); dialog->setStyleSheet(themed);
}

}
