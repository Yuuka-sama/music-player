#include "MainWindow.h"

#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("MyPlayer");
    QApplication::setOrganizationName("MyPlayer");

    MainWindow window;
    window.show();

    return app.exec();
}
