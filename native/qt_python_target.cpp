// Native Qt Test harness for an explicitly requested PySide target. Only the
// generated program and its SDK run under the selected target interpreter.
#define Py_LIMITED_API 0x030b0000
#include "../resources/targets/behaviour/gui_events.h"
#include <Python.h>
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <iostream>
#include <map>
#include <memory>
#include <tuple>
namespace {
using Obj = std::unique_ptr<PyObject, decltype(&Py_DecRef)>;
Obj own(PyObject *p) {
  if (!p)
    throw std::runtime_error("Target interpreter call failed");
  return Obj(p, &Py_DecRef);
}
Obj module(const char *name) { return own(PyImport_ImportModule(name)); }
Obj attr(PyObject *o, const char *key) {
  return own(PyObject_GetAttrString(o, key));
}
template <class... A> Obj call(PyObject *f, A... args) {
  return own(PyObject_CallFunctionObjArgs(f, args...,
                                          static_cast<PyObject *>(nullptr)));
}
template <class... A> Obj method(PyObject *o, const char *name, A... args) {
  return call(attr(o, name).get(), args...);
}
Obj string(const QString &text) {
  auto utf = text.toUtf8();
  return own(PyUnicode_FromStringAndSize(utf.data(), utf.size()));
}
QString text(PyObject *o) {
  Py_ssize_t size = 0;
  auto s = PyUnicode_AsUTF8AndSize(o, &size);
  if (!s)
    throw std::runtime_error("Expected target text");
  return QString::fromUtf8(s, size);
}
void set(PyObject *o, const char *k, PyObject *v) {
  if (PyObject_SetAttrString(o, k, v) < 0)
    throw std::runtime_error("Cannot set target attribute");
}
Obj from_json(QJsonValue v) {
  auto s = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
  return method(module("json").get(), "loads",
                string(QString::fromUtf8(s.mid(1, s.size() - 2))).get());
}
QJsonValue to_json(PyObject *v) {
  auto s = text(method(module("json").get(), "dumps", v).get()).toUtf8();
  auto a = QJsonDocument::fromJson("[" + s + "]").array();
  if (a.size() != 1)
    throw std::runtime_error("Invalid target observation");
  return a.first();
}
QWidget &widget(PyObject *o) {
  auto addresses = method(module("shiboken6").get(), "getCppPointer", o);
  auto pointer = PyLong_AsVoidPtr(PyTuple_GetItem(addresses.get(), 0));
  if (!pointer || PyErr_Occurred())
    throw std::runtime_error("Missing native PySide widget");
  return *static_cast<QWidget *>(pointer);
}
void snapshot(QWidget &w, bool preview) {
  if (preview && !w.grab().save("/output/preview.png"))
    throw std::runtime_error("Cannot record preview");
}
Obj dialogs(const QJsonObject &choices) {
  auto result = method(module("unittest.mock").get(), "Mock");
  auto itertools = module("itertools");
  for (auto [key, name, fallback] :
       {std::tuple{"open", "open_path", ""},
        std::tuple{"save", "save_path", ""},
        std::tuple{"confirm", "confirm", "cancel"}}) {
    auto endless = method(itertools.get(), "repeat", string(fallback).get());
    auto seq = method(itertools.get(), "chain",
                      from_json(choices[key].toArray()).get(), endless.get());
    set(attr(result.get(), name).get(), "side_effect", seq.get());
  }
  return result;
}
QJsonObject state(PyObject *app) {
  auto fields = own(PyMapping_Keys(attr(app, "fields").get()));
  QJsonObject values;
  auto n = PySequence_Size(fields.get());
  if (n < 0)
    throw std::runtime_error("Invalid target fields");
  for (Py_ssize_t i = 0; i < n; ++i) {
    auto k = own(PySequence_GetItem(fields.get(), i));
    values[text(k.get())] = to_json(method(app, "get", k.get()).get());
  }
  return values;
}
QJsonArray behaviour(const QJsonObject &request, PyObject *target) {
  QJsonArray out;
  for (auto item : request["scenarios"].toArray()) {
    auto scenario = item.toObject();
    auto chooser = dialogs(scenario["dialogs"].toObject());
    auto app = method(target, "ApplicationWindow", chooser.get());
    auto &w = widget(app.get());
    if (!scenario["initial"].toObject().isEmpty())
      method(app.get(), "commit", from_json(scenario["initial"]).get());
    method(app.get(), "refresh");
    w.show();
    qApp->processEvents();
    QJsonArray trace;
    for (auto event : scenario["events"].toArray()) {
      drive_event(w, event.toObject());
      qApp->processEvents();
      if (scenario["trace"].toBool())
        trace.append(state(app.get()));
    }
    QJsonObject labels;
    for (auto *l : w.findChildren<QLabel *>())
      if (!l->objectName().isEmpty())
        labels[l->objectName()] = l->text();
    QJsonObject observation{
        {"state", state(app.get())},
        {"labels", labels},
        {"error", text(attr(app.get(), "error_message").get())},
        {"paths", to_json(attr(app.get(), "paths").get())},
        {"dirty", w.isWindowModified()},
        {"visible", w.isVisible()},
        {"trace", trace}};
    snapshot(w, out.empty() && request["preview"].toBool());
    out.append(observation);
    auto confirm = attr(chooser.get(), "confirm");
    set(confirm.get(), "side_effect", Py_None);
    set(confirm.get(), "return_value", string("discard").get());
    w.close();
    qApp->processEvents();
  }
  return out;
}
QString value_error() {
  PyObject *type = nullptr, *value = nullptr, *tb = nullptr;
  PyErr_Fetch(&type, &value, &tb);
  PyErr_NormalizeException(&type, &value, &tb);
  Obj t(type, Py_DecRef), v(value, Py_DecRef), trace(tb, Py_DecRef);
  if (!v)
    throw std::runtime_error("Missing expression error");
  return text(own(PyObject_Str(v.get())).get());
}
QJsonObject calculator(const QJsonObject &request, PyObject *target) {
  QJsonArray expressions, scenarios;
  auto evaluate = attr(target, "evaluate_expression");
  for (auto it : request["expressions"].toArray()) {
    auto arg = string(it.toString());
    Obj value(PyObject_CallFunctionObjArgs(evaluate.get(), arg.get(),
                                           static_cast<PyObject *>(nullptr)),
              Py_DecRef);
    if (value)
      expressions.append(
          QJsonObject{{"value", to_json(value.get())}, {"error", ""}});
    else if (PyErr_ExceptionMatches(PyExc_ValueError))
      expressions.append(
          QJsonObject{{"value", QJsonValue::Null}, {"error", value_error()}});
    else
      throw std::runtime_error("Unexpected target expression error");
  }
  const std::map<QString, Qt::Key> keys{{"Return", Qt::Key_Return},
                                        {"Enter", Qt::Key_Enter},
                                        {"Escape", Qt::Key_Escape},
                                        {"Backspace", Qt::Key_Backspace},
                                        {"Delete", Qt::Key_Delete}};
  for (auto item : request["gui"].toArray()) {
    auto app = method(target, "ApplicationWindow");
    auto &w = widget(app.get());
    w.show();
    qApp->processEvents();
    auto display = w.findChild<QLineEdit *>("display");
    if (!display)
      throw std::runtime_error("Missing calculator display");
    QJsonArray trace;
    for (auto raw : item.toObject()["events"].toArray()) {
      auto event = raw.toObject();
      if (event.contains("button"))
        drive_event(w, event);
      else if (event.contains("text"))
        QTest::keyClicks(&w, event["text"].toString());
      else
        QTest::keyClick(&w, keys.at(event["key"].toString()));
      qApp->processEvents();
      trace.append(display->text());
    }
    QStringList ids;
    for (auto *b : w.findChildren<QPushButton *>())
      ids.append(b->objectName());
    ids.sort();
    auto controller = attr(app.get(), "controller");
    QJsonValue memory(QJsonValue::Null);
    if (PyObject_HasAttrString(controller.get(), "memory"))
      memory = to_json(attr(controller.get(), "memory").get());
    snapshot(w, scenarios.empty() && request["preview"].toBool());
    scenarios.append(
        QJsonObject{{"display", display->text()},
                    {"memory", memory},
                    {"error", text(attr(controller.get(), "error").get())},
                    {"buttons", QJsonArray::fromStringList(ids)},
                    {"title", w.windowTitle()},
                    {"trace", trace}});
    w.close();
    qApp->processEvents();
  }
  return {{"expressions", expressions},
          {"gui", scenarios},
          {"toolkit", qVersion()}};
}
PyObject *check(PyObject *, PyObject *) try {
  std::string input((std::istreambuf_iterator<char>(std::cin)),
                    std::istreambuf_iterator<char>());
  QJsonParseError err;
  auto request =
      QJsonDocument::fromJson(QByteArray::fromStdString(input), &err).object();
  if (err.error != QJsonParseError::NoError)
    throw std::runtime_error("Invalid target test request");
  auto target = module("program");
  auto widgets = module("PySide6.QtWidgets");
  auto app = method(widgets.get(), "QApplication", own(PyList_New(0)).get());
  QApplication::setStyle("Fusion");
  auto result = request.contains("expressions")
                    ? QJsonDocument(calculator(request, target.get()))
                    : QJsonDocument(behaviour(request, target.get()));
  std::cout << result.toJson(QJsonDocument::Compact).constData() << std::endl;
  Py_RETURN_NONE;
} catch (const std::exception &e) {
  if (!PyErr_Occurred())
    PyErr_SetString(PyExc_RuntimeError, e.what());
  return nullptr;
}
PyMethodDef methods[] = {{"check", check, METH_NOARGS,
                          "Run native Qt input and observation checks."},
                         {nullptr, nullptr, 0, nullptr}};
PyModuleDef definition = {PyModuleDef_HEAD_INIT,
                          "unllm_qt_target",
                          nullptr,
                          -1,
                          methods,
                          nullptr,
                          nullptr,
                          nullptr,
                          nullptr};
} // namespace
PyMODINIT_FUNC PyInit_unllm_qt_target() { return PyModule_Create(&definition); }
