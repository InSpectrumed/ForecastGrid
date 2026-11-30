QT += quick

CONFIG += c++17

INCLUDEPATH += $$PWD/webview2

LIBS += -lole32 -loleaut32 -luuid -luser32

SOURCES += \
    main.cpp

RESOURCES += \
    qml.qrc
