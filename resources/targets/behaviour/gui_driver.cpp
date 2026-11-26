// External Qt Test harness; observation.h is generated from state types.
#define UNLLM_APP_LIBRARY
#include "program.cpp"
#include <QtTest/QTest>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <iostream>
#include "observation.h"
#include "gui_events.h"

int main(int argc,char** argv) {
    QApplication application(argc,argv);application.setStyle("Fusion");
    std::string raw((std::istreambuf_iterator<char>(std::cin)),std::istreambuf_iterator<char>());
    auto request=QJsonDocument::fromJson(QByteArray::fromStdString(raw)).object();
    QJsonArray results;int index=0;
    for(const auto& item:request["scenarios"].toArray()) {
        auto scenario=item.toObject();auto choices=scenario["dialogs"].toObject();
        auto take=[&](const QString& key,const std::string& fallback="") {
            auto values=choices[key].toArray();if(values.isEmpty())return fallback;
            auto value=values.takeAt(0).toString();choices[key]=values;return bytes(value);
        };
        Dialogs dialogs;
        dialogs.open_path=[&](QWidget*){return take("open");};
        dialogs.save_path=[&](QWidget*){return take("save");};
        dialogs.confirm=[&](QWidget*,const std::string&){return take("confirm","cancel");};
        ApplicationWindow window(dialogs);
        initialize_state(window,scenario["initial"].toObject());
        window.refresh();window.show();application.processEvents();
        QJsonArray trace;
        for(const auto& event_value:scenario["events"].toArray()) {
            auto event=event_value.toObject();
            drive_event(window, event);
            application.processEvents();
            if(scenario["trace"].toBool())trace.append(observe_state(window));
        }
        QJsonObject labels,paths;
        for(auto* label:window.findChildren<QLabel*>())if(!label->objectName().isEmpty())labels[label->objectName()]=label->text();
        for(const auto& [name,path]:window.paths)paths[qtext(name)]=qtext(path);
        QJsonObject observation;observation["state"]=observe_state(window);observation["labels"]=labels;
        observation["paths"]=paths;observation["error"]=qtext(window.error_message);
        observation["dirty"]=window.isWindowModified();observation["visible"]=window.isVisible();observation["trace"]=trace;results.append(observation);
        if(index++==0&&request["preview"].toBool())window.grab().save("/output/preview.png");
        window.dialogs.confirm=[](QWidget*,const std::string&){return std::string("discard");};
        window.close();application.processEvents();
    }
    std::cout<<QJsonDocument(results).toJson(QJsonDocument::Compact).constData()<<'\n';
}
