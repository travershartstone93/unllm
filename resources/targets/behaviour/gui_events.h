#pragma once
#include <QDoubleSpinBox>
#include <QJsonObject>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QtTest/QTest>
#include <algorithm>
#include <stdexcept>
inline void drive_event(QWidget &window, const QJsonObject &event) {
  if (event.contains("input") || event.contains("type")) {
    auto id = event.contains("input") ? event["input"].toString()
                                      : event["type"].toString();
    auto *edit = window.findChild<QPlainTextEdit *>(id);
    auto *line = window.findChild<QLineEdit *>(id);
    auto text = event["text"].toString();
    if (!edit && !line)
      throw std::runtime_error("Missing editable widget");
    if (edit) {
      edit->setFocus();
      if (event.contains("type"))
        QTest::keyClicks(edit, text);
      else {
        edit->selectAll();
        edit->insertPlainText(text);
      }
    } else {
      line->setFocus();
      if (event.contains("type"))
        QTest::keyClicks(line, text);
      else {
        line->selectAll();
        line->insert(text);
      }
    }
  } else if (event.contains("number")) {
    auto *spin = window.findChild<QDoubleSpinBox *>(event["number"].toString());
    if (!spin)
      throw std::runtime_error("Missing numeric widget");
    spin->setFocus();
    spin->selectAll();
    auto text = event.contains("text")
                    ? event["text"].toString()
                    : QString::number(event["value"].toDouble(), 'g', 15);
    QTest::keyClicks(spin, text);
    QTest::keyClick(spin, Qt::Key_Return);
  } else if (event.contains("button")) {
    auto *button = window.findChild<QPushButton *>(event["button"].toString());
    if (!button)
      throw std::runtime_error("Missing button");
    QTest::mouseClick(button, Qt::LeftButton);
  } else if (event.contains("key")) {
    auto id = event["target"].toString();
    QWidget *widget = window.findChild<QWidget *>(id);
    if (!widget)
      throw std::runtime_error("Missing shortcut widget");
    widget->setFocus();
    QTest::keySequence(widget, QKeySequence(event["key"].toString()));
  } else if (event.contains("select") || event.contains("check")) {
    auto id = event.contains("select") ? event["select"].toString()
                                       : event["check"].toString();
    auto *widget = window.findChild<QListWidget *>(id);
    if (!widget)
      throw std::runtime_error("Missing record view");
    auto *item = widget->item(event["row"].toInt());
    if (!item)
      throw std::runtime_error("Missing record row");
    QTest::mouseClick(widget->viewport(), Qt::LeftButton, Qt::NoModifier,
                      widget->visualItemRect(item).center());
    if (event.contains("check") &&
        (item->checkState() == Qt::Checked) != event["value"].toBool()) {
      widget->setFocus();
      QTest::keyClick(widget, Qt::Key_Space);
    }
  } else if (event.contains("wait_ms"))
    QTest::qWait(std::clamp(event["wait_ms"].toInt(), 0, 2000));
  else if (event["close"].toBool())
    window.close();
  else
    throw std::runtime_error("Unknown test event");
}
