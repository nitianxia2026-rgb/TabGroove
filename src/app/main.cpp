#include "TabGrooveFacade.h"
#include "ui/MainWindow.h"
#include <QApplication>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    tabgroove::TabGrooveFacade facade;
    tabgroove::MainWindow window(facade);
    window.show();
    return app.exec();
}
